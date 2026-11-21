#include <vector>
#include <print>
#include <map>

#include "ssa.h"
#include "cfg.h"
#include "liveness.h"
#include "dominance.h"

using namespace std;

// Check all instructions in block to see if reg is written to
// ignores phis
bool containsWriteToReg(int reg, const CFGBlock& block) {
    size_t numInstr = block.instrs.size();
    for(size_t i = 0; i < numInstr; i++) {
        const CFGInstr& instr = block.instrs[i];
        if(instr.dest == reg) {
            return true;
        }
    }
    return false;
}

void placePhis(CFG* cfg, const Liveness& liveness, const Dominance& dominance) {
    size_t numBlocks = cfg->blocks.size();
    size_t numRegs = cfg->symbolTable.regCount;
    for(size_t reg = 0; reg < numRegs; reg++) {
        BitSet phiAddedToBlock(numBlocks);
        BitSet allWriters(numBlocks);
        vector<int> writers;
        // check if block 0 is a writer
        if(reg < cfg->symbolTable.parameters.size() || containsWriteToReg(reg, cfg->blocks[0])) {
            writers.push_back(0);
            allWriters.add(0);
        }
        // check for all other writers
        for(size_t b = 1; b < numBlocks; b++) {
            if(containsWriteToReg(reg, cfg->blocks[b])) {
                writers.push_back(b);
                allWriters.add(b);
            }
        }
        while (!writers.empty()) {
            int writerBlock = writers.back();
            writers.pop_back();

            vector<int> domF = dominance.domF[writerBlock].toVector();
            for(size_t i = 0; i < domF.size(); i++) {
                int frontier = domF[i];
                if(liveness.liveIn[frontier].contains(reg) && !phiAddedToBlock.contains(frontier)) {
                    CFGPhi phi(reg);
                    for(size_t p = 0; p < cfg->blocks[frontier].preds.size(); p++) {
                        int pred = cfg->blocks[frontier].preds[p];
                        phi.incoming[pred] = CFGOperand(CFGOperandType::Reg, reg);
                    }
                    cfg->blocks[frontier].phis.push_back(phi);
                    phiAddedToBlock.add(frontier);
                    if(!allWriters.contains(frontier)) {
                        writers.push_back(frontier);
                        allWriters.add(frontier);
                    }
                }
            }
        }
    }
}

// returns if the dest was renamed
bool renamePhi(CFGPhi& phi, CFGSymbolTable& symbolTable, vector<vector<int>>& regStacks) {
    int dest = phi.dest;
    if(!regStacks[dest].empty()) {
        int newDest = symbolTable.getReg();
        phi.dest = newDest;
        regStacks[dest].push_back(newDest);
        return true;
    } else {
        regStacks[dest].push_back(dest);
        return false;
    }
}

// returns if the dest was renamed
bool renameInstr(CFGInstr& instr, CFGSymbolTable& symbolTable, vector<vector<int>>& regStacks) {
    // rename lhs op
    if(instr.lhs.type == CFGOperandType::Reg && regStacks[instr.lhs.value].size() > 1) {
        instr.lhs.value = regStacks[instr.lhs.value].back();
    }
    
    // rename rhs op
    if(instr.rhs.type == CFGOperandType::Reg && regStacks[instr.rhs.value].size() > 1) {
        instr.rhs.value = regStacks[instr.rhs.value].back();
    }

    // rename dest
    if(regStacks[instr.dest].empty()) {
        regStacks[instr.dest].push_back(instr.dest);
        return false;
    } else {
        int dest = instr.dest;
        int newDest = symbolTable.getReg();
        instr.dest = newDest;
        regStacks[dest].push_back(newDest);
        return true;
    }
}

void renameTerm(CFGTerminator& term, vector<vector<int>>& regStacks) {
    switch(term.type) {
        case CFGTerminatorType::Branch :  
        case CFGTerminatorType::Return : 
            if(term.value.type == CFGOperandType::Reg && regStacks[term.value.value].size() > 1) {
                term.value.value = regStacks[term.value.value].back();
            }
            break;
        case CFGTerminatorType::Jump   : 
        case CFGTerminatorType::None   : 
            break;
    }
}

void rename(CFG* cfg, const Dominance& dominance) {
    size_t numBlocks = cfg->blocks.size();
    size_t numRegs = cfg->symbolTable.regCount;

    DominatorTree domTree = dominance.toTree();
    
    // regStack[<reg>] = stack of renamed values
    vector<vector<int>> regStacks(numRegs);
    // renamedCount[<block>][<reg>] = number of new names var recieved while renaming block
    vector<vector<int>> renamedCount(numBlocks, vector<int>(numRegs, 0));

    for(size_t p = 0; p < cfg->symbolTable.parameters.size(); p++) {
        regStacks[p].push_back(p);
    }
    
    vector<int> blocksToIter = {0};
    int currentBlock = -1;
    BitSet blocksVisited(numBlocks);
    
    while(!blocksToIter.empty()) {
        currentBlock = blocksToIter.back();
        blocksToIter.pop_back();
        if(!blocksVisited.contains(currentBlock)) {
            // visiting this block on the way down the tree - do renaming
            for(size_t p = 0; p < cfg->blocks[currentBlock].phis.size(); p++) {
                CFGPhi& phi = cfg->blocks[currentBlock].phis[p];
                int origDest = phi.dest;
                bool renamedDest = renamePhi(phi, cfg->symbolTable, regStacks);
                if(renamedDest) {
                    renamedCount[currentBlock][origDest]++;
                }
            }
            for(size_t i = 0; i < cfg->blocks[currentBlock].instrs.size(); i++) {
                CFGInstr& instr = cfg->blocks[currentBlock].instrs[i];
                int origDest = instr.dest;
                bool renamedDest = renameInstr(instr, cfg->symbolTable, regStacks);
                if(renamedDest) {
                    renamedCount[currentBlock][origDest]++;
                }
            }
            renameTerm(cfg->blocks[currentBlock].terminator, regStacks);

            // rename incoming regs for succesor blocks
            for(size_t s = 0; s < cfg->blocks[currentBlock].succs.size(); s++) {
                int succ = cfg->blocks[currentBlock].succs[s];
                for(size_t p = 0; p < cfg->blocks[succ].phis.size(); p++) {
                    CFGPhi& phi = cfg->blocks[succ].phis[p];
                    CFGOperand& op = phi.incoming[currentBlock];
                    if(op.type == CFGOperandType::Reg) {
                        if(!regStacks[op.value].empty()) {
                            op.value = regStacks[op.value].back();
                        }
                    }
                }
            }
            
            // record next blocks to visit
            blocksVisited.add(currentBlock);
            blocksToIter.push_back(currentBlock);
            for(size_t b = 0; b < domTree.children[currentBlock].size(); b++) {
                blocksToIter.push_back(domTree.children[currentBlock][b]);
            }
        } else {
            // visiting this block on the way up the tree - pop regs
            for(size_t r = 0; r < numRegs; r++) {
                if(renamedCount[currentBlock][r] > 0) {
                    regStacks[r].resize(regStacks[r].size() - renamedCount[currentBlock][r]);
                }
            }
        }
    }
}

void toSSA(CFG* cfg) {
    Liveness liveness = computeLiveness(cfg);
    Dominance dominance = computeDominance(cfg);

    placePhis(cfg, liveness, dominance);
    rename(cfg, dominance);
}

template<typename... Args>
bool check(bool cond, std::format_string<Args...> fmt, Args&&... args) {
    if(!cond) {
        std::print(stderr, "Error: ");
        std::println(stderr, fmt, std::forward<Args>(args)...);
    }
    return cond;
}

bool operandIsLegalValue(const CFGOperand& operand, const CFGSymbolTable& symbolTable) {
    switch(operand.type) {
        case CFGOperandType::None : return false;
        case CFGOperandType::Reg : return operand.value >= 0 && operand.value < (int) symbolTable.regCount;
        case CFGOperandType::Imm : return true;
        default: return false;
    }
}

bool verifySSA(CFG* cfg) {

    bool valid = true;

    size_t numBlocks = cfg->blocks.size();
    size_t numRegs = cfg->symbolTable.regCount;

    for(size_t b = 0; b < numBlocks; b ++) {
        const CFGBlock& block = cfg->blocks[b];

        // check block is successor to predecessors
        for(size_t p = 0; p < block.preds.size(); p++) {
            bool matches = false;
            int pred = block.preds[p];
            for(size_t ps = 0; ps < cfg->blocks[pred].succs.size(); ps++) {
                if(cfg->blocks[pred].succs[ps] == (int)b) {
                    matches = true;
                    break;
                }
            }
            valid &= check(matches, "Block {} has {} as a predecessor but block {} does not have block {} as a successor",
                    b, pred, pred, b);
        }

        // check block is predecessor to successors
        for(size_t s = 0; s < block.succs.size(); s++) {
            bool matches = false;
            int succ = block.succs[s];
            for(size_t sp = 0; sp < cfg->blocks[succ].preds.size(); sp++) {
                if(cfg->blocks[succ].preds[sp] == (int)b) {
                    matches = true;
                    break;
                }
            }
            valid &= check(matches, "Block {} has {} as a predecessor but block {} does not have block {} as a successor",
                    b, succ, succ, b);
        }
    }

    // Root block has no predecessors
    valid &= check(cfg->blocks[0].preds.size() == 0, "Root block has predecessors");

    // Check each reg is assigned to exactly once
    // Check each dest and all operands are valid
    // check terminator is valid and block has expected number of succesors
    // each phis incoming list exactly matches block predecessors
    BitSet regsAssigned(numRegs);
    for(size_t param = 0; param < cfg->symbolTable.parameters.size(); param++) {
        regsAssigned.add(param);
    }
    for(size_t b = 0; b < numBlocks; b ++) {
        const CFGBlock& block = cfg->blocks[b];
        BitSet predBlocks(numBlocks);
        for(int p : block.preds) {
            predBlocks.add(p);
        }
        for(size_t p = 0; p < block.phis.size(); p++) {
            const CFGPhi& phi = block.phis[p];
            valid &= check(phi.dest >= 0 && phi.dest < (int)numRegs, "Block {} phi {} has write to illegal reg {}", b, p, phi.dest);
            valid &= check(!regsAssigned.contains(phi.dest) || phi.dest >= (int)cfg->symbolTable.parameters.size(), "Block {} phi {} is write to parameter r{}", b, p, phi.dest);
            valid &= check(!regsAssigned.contains(phi.dest) || phi.dest < (int)cfg->symbolTable.parameters.size(), "Multiple writes to r{}", phi.dest);
            regsAssigned.add(phi.dest);
            BitSet incomingBlocks(numBlocks);
            for(const auto& [predBlock, operand] : phi.incoming) {
                valid &= check(predBlock >= 0 && predBlock < (int)numBlocks, "Block {} phi {} has reference to illegal block {}", b, p, predBlock);
                valid &= check(operandIsLegalValue(operand, cfg->symbolTable), "Block {} phi {} has illegal operand from block {}", b, p, predBlock);
                incomingBlocks.add(predBlock);
            }
            valid &= check(predBlocks == incomingBlocks, "Block {} phi {} list of incoming blocks does not match the blocks predecessors", b, p);
        }
        
        for(size_t i = 0; i < block.instrs.size(); i++) {
            const CFGInstr& instr = block.instrs[i];
            valid &= check(!regsAssigned.contains(instr.dest) || instr.dest >= (int)cfg->symbolTable.parameters.size(), "Block {} instr {} is write to parameter r{}", b, i, instr.dest);
            valid &= check(!regsAssigned.contains(instr.dest) || instr.dest < (int)cfg->symbolTable.parameters.size(), "Multiple writes to r{}", instr.dest);
            regsAssigned.add(instr.dest);
            switch(instr.type) {
                case CFGInstrType::Copy : 
                    valid &= check(operandIsLegalValue(instr.lhs, cfg->symbolTable), "Block {} instr {} has illegal lhs", b, i);
                    valid &= check(instr.rhs.type == CFGOperandType::None, "Block {} instr {} is single op instr - rhs is not None type", b, i);
                    break;
                case CFGInstrType::Add  :
                case CFGInstrType::Sub  :
                case CFGInstrType::Mul  :
                case CFGInstrType::Div  :
                case CFGInstrType::Mod  :
                case CFGInstrType::LT   :
                case CFGInstrType::GT   :
                case CFGInstrType::LTEQ :
                case CFGInstrType::GTEQ :
                case CFGInstrType::EQ   : 
                    valid &= check(operandIsLegalValue(instr.lhs, cfg->symbolTable), "Block {} instr {} has illegal lhs", b, i);
                    valid &= check(operandIsLegalValue(instr.rhs, cfg->symbolTable), "Block {} instr {} has illegal rhs", b, i);
                    break;
                case CFGInstrType::None : 
                    valid &= check(false, "Block {} instr {} has none type", b, i); 
                    break;
            }
        }

        // check terminator is valid and block has expected number of successors
        const CFGTerminator& terminator = block.terminator;
        switch(terminator.type) {
            case CFGTerminatorType::None : 
                valid &= check(false, "block {} has None type terminator", b);
                break;
            case CFGTerminatorType::Jump : 
                valid &= check(block.succs.size() == 1, "block {} has jump terminator but has {} succesors", b, block.succs.size());
                valid &= check(terminator.value.type == CFGOperandType::None, "block {} with terminator type Jump has value which is not None type", b);
                break;
            case CFGTerminatorType::Branch :
                valid &= check(block.succs.size() == 2, "block {} has branch terminator but has {} succesors", b, block.succs.size());
                valid &= check(operandIsLegalValue(terminator.value, cfg->symbolTable), "block {} with terminator type Branch has illegal operand", b);
                break;
            case CFGTerminatorType::Return : 
                valid &= check(block.succs.size() == 0, "block {} has return terminator but has {} succesors", b, block.succs.size());
                valid &= check(operandIsLegalValue(terminator.value, cfg->symbolTable), "block {} with terminator type Return has illegal value", b);
                break;
        }
    }
    for(size_t r = 0; r < numRegs; r++) {
        valid &= check(regsAssigned.contains(r), "r{} is never written to", r);
    }

    // TODO: check that every use of every reg is after def

    return valid;
}