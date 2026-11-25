#include <string>
#include <print>

#include "optimization.h"
#include "bitset.h"
#include "cfg.h"

using namespace std;

bool compressBlocks(CFG* cfg) {
    // build list of non-orphan blocks
    BitSet liveBlocks(cfg->blocks.size());
    vector<int> blocksToIter = {0};
    int currentBlock;
    while(blocksToIter.size() != 0) {
        currentBlock = blocksToIter.back();
        blocksToIter.pop_back();
        if(!liveBlocks.contains(currentBlock)) {
            liveBlocks.add(currentBlock);
            for(size_t s = 0; s < cfg->blocks[currentBlock].succs.size(); s++) {
                blocksToIter.push_back(cfg->blocks[currentBlock].succs[s]);
            }
        }
    }

    // early return if all blocks are live
    if(liveBlocks.isFull()) {
        return false;
    }
    
    // shift blocks to overwrite dead blocks
    size_t livePtr = 0;
    vector<int> newBlockId(cfg->blocks.size());
    for(size_t b = 0; b < cfg->blocks.size(); b++) {
        if(!liveBlocks.contains(b)) {
            newBlockId[b] = -1;
        } else {
            if(livePtr != b) {
                cfg->blocks[livePtr] = cfg->blocks[b];
            }
            newBlockId[b] = livePtr;
            livePtr++;
        }
    }
    cfg->blocks.erase(cfg->blocks.begin() + livePtr, cfg->blocks.end());

    // rename blocks
    for(size_t b = 0; b < cfg->blocks.size(); b++) {
        CFGBlock& block = cfg->blocks[b];
        block.id = b;
        for(size_t p = 0; p < block.phis.size(); p ++) {
            CFGPhi& phi = block.phis[p];
            map<int, CFGOperand> newIncoming;
            for(auto& [incomingBlock, operand] : phi.incoming) {
                if(newBlockId[incomingBlock] >= 0) {
                    newIncoming[newBlockId[incomingBlock]] = operand;
                }
            }
            phi.incoming = newIncoming;
        }
        for(size_t s = 0; s < block.succs.size(); s++) {
            block.succs[s] = newBlockId[block.succs[s]];
        }
        vector<int> newPreds;
        for(size_t p = 0; p < block.preds.size(); p++) {
            if(newBlockId[block.preds[p]] >= 0) {
                newPreds.push_back(newBlockId[block.preds[p]]);
            }
        }
        block.preds = newPreds;
    }
    return true;
}

bool compressRegs(CFG* cfg) {
    // Count number of live registers (assumes all regs are written to)
    BitSet liveRegs(cfg->symbolTable.regCount);
    for(size_t p = 0; p < cfg->symbolTable.paramCount; p++) {
        liveRegs.add(p);
    }
    for(size_t b = 0; b < cfg->blocks.size(); b++) {
        CFGBlock& block = cfg->blocks[b];
        for(size_t p = 0; p < block.phis.size(); p ++) {
            CFGPhi& phi = block.phis[p];
            liveRegs.add(phi.dest);
        }
        for(size_t i = 0; i < block.instrs.size(); i++) {
            CFGInstr& instr = block.instrs[i];
            liveRegs.add(instr.dest);
        }
    }

    // return early if all regs are used
    if(liveRegs.isFull()) {
        return false;
    }

    // Count number of live regs and each regs new id
    int numLiveRegs = 0;
    vector<int> newRegId(cfg->symbolTable.regCount);
    for(size_t r = 0; r < cfg->symbolTable.regCount; r++) {
        if(liveRegs.contains(r)) {
            newRegId[r] = numLiveRegs;
            numLiveRegs++;
        } else {
            newRegId[r] = -1;
        }
    }

    // rename regs
    for(size_t b = 0; b < cfg->blocks.size(); b++) {
        CFGBlock& block = cfg->blocks[b];
        for(size_t p = 0; p < block.phis.size(); p ++) {
            CFGPhi& phi = block.phis[p];
            phi.dest = newRegId[phi.dest];
            for(auto& [_, operand] : phi.incoming) {
                if(operand.type == CFGOperandType::Reg) {
                    operand.value = newRegId[operand.value];
                }
            }
        }
        for(size_t i = 0; i < block.instrs.size(); i++) {
            CFGInstr& instr = block.instrs[i];
            instr.dest = newRegId[instr.dest];
            if(instr.lhs.type == CFGOperandType::Reg) {
                instr.lhs.value = newRegId[instr.lhs.value];
            }
            if(instr.rhs.type == CFGOperandType::Reg) {
                instr.rhs.value = newRegId[instr.rhs.value];
            }
        }
        CFGTerminator& term = block.terminator;
        if(term.value.type == CFGOperandType::Reg) {
            term.value.value = newRegId[term.value.value];
        }
    }
    cfg->symbolTable.regCount = numLiveRegs;
    return true;
}

void spliceOut(CFG* cfg, int blockId) {
    CFGBlock& block = cfg->blocks[blockId];
    int targetBlockId = block.succs[0];
    CFGBlock& targetBlock = cfg->blocks[targetBlockId];
    map<int, CFGOperand> phiOperands; // keyed by phis dest
    for(CFGPhi& phi : targetBlock.phis) {
        map<int, CFGOperand> newIncoming;
        for(auto& [inBlock, operand] : phi.incoming) {
            if(inBlock == blockId) {
                phiOperands[phi.dest] = operand;
            } else {
                newIncoming[inBlock] = operand;
            }
        }
        phi.incoming = newIncoming;
    }
    cfg->removeEdge(blockId, targetBlockId);
    for(int pred : block.preds) {
        CFGBlock& predBlock = cfg->blocks[pred];
        for(size_t ps = 0; ps < predBlock.succs.size(); ps++) {
            if(predBlock.succs[ps] == blockId) {
                predBlock.succs[ps] = targetBlockId;
            }
        }
        targetBlock.preds.push_back(pred);
        for(CFGPhi& phi : targetBlock.phis) {
            if(phi.incoming.contains(pred) && phi.incoming[pred] != phiOperands[phi.dest]) {
                throw logic_error("Splicing block corrupts phi");
            }
            phi.incoming[pred] = phiOperands[phi.dest];
        }
    }
    block.terminator.type = CFGTerminatorType::None;
    block.preds = {};
}

// merge b into its successor
void merge(CFG* cfg, int blockId) {
    CFGBlock& block = cfg->blocks[blockId];
    CFGTerminator& term = block.terminator;
    int succId = block.succs[0];
    CFGBlock& succBlock = cfg->blocks[succId];
    block.instrs.append_range(succBlock.instrs);
    term = succBlock.terminator;
    cfg->removeEdge(blockId, succId);

    for(int succSucc : succBlock.succs) {
        CFGBlock& succSuccBlock = cfg->blocks[succSucc];
        for(CFGPhi& phi : succSuccBlock.phis) {
            map<int, CFGOperand> newIncoming;
            for(auto& [inBlock, operand] : phi.incoming) {
                if(inBlock == succId) {
                    newIncoming[blockId] = operand;
                } else {
                    newIncoming[inBlock] = operand;
                }
            }
            phi.incoming = newIncoming;
        }
    }
    for(int succSucc : succBlock.succs) {
        cfg->removeEdge(succId, succSucc);
        cfg->addEdge(blockId, succSucc);
    }
    succBlock = CFGBlock(succId);
}

void straigtenBranch(CFG* cfg, int blockId, int succId) {
    CFGBlock& block = cfg->blocks[blockId];
    CFGTerminator& term = block.terminator;

    while(!block.succs.empty()) {
        cfg->removeEdge(blockId, block.succs[0]);
    }
    cfg->addEdge(blockId, succId);
    term.type = CFGTerminatorType::Jump;
    term.value.type = CFGOperandType::None;
}

bool simplify(CFG* cfg) {
    bool anyChange = false;
    bool changed = true;
    while(changed) {
        changed = false;

        // eliminate empty blocks
        for(size_t b = 1; b < cfg->blocks.size(); b++) {
            CFGBlock& block = cfg->blocks[b];
            CFGTerminator& term = block.terminator;
            if(term.type == CFGTerminatorType::Jump && block.instrs.empty() && block.phis.empty()) {
                if(b != 0 || cfg->blocks[block.succs[0]].phis.empty()) {
                    spliceOut(cfg, b);
                    changed = true;
                }
            }
        }

        // merge blocks that always run in order
        for(size_t b = 0; b < cfg->blocks.size(); b++) {
            CFGBlock& block = cfg->blocks[b];
            CFGTerminator& term = block.terminator;
            if(term.type == CFGTerminatorType::Jump) {
                int succId = block.succs[0];
                CFGBlock& succBlock = cfg->blocks[succId];
                if(succBlock.preds.size() == 1 && succBlock.phis.empty()) {
                    // merge
                    merge(cfg, b);
                    changed = true;
                }
            }
        }

        // remove branches with const condition or same dest
        for(size_t b = 0; b < cfg->blocks.size(); b++) {
            CFGBlock& block = cfg->blocks[b];
            CFGTerminator& term = block.terminator;
            if(term.type == CFGTerminatorType::Branch) {
                if(block.succs[0] == block.succs[1]) {
                    straigtenBranch(cfg, b, block.succs[0]);
                    changed = true;
                } else if(term.value.type == CFGOperandType::Imm) {
                    println("{}", b);
                    int targetBlock = term.value.value ? block.succs[0] : block.succs[1];
                    straigtenBranch(cfg, b, targetBlock);
                    changed = true;
                }
            }
        }
        anyChange |= changed;
    }
    return anyChange;
}

bool optimize(CFG* cfg) {
    bool changed;
    size_t loopCount = 0;
    do {
        changed = false;
        changed |= optimDCE(cfg);
        changed |= compressRegs(cfg);
        changed |= simplify(cfg);
        changed |= compressBlocks(cfg);
        loopCount += 1;
    } while(changed && loopCount < MAX_PASSES);

    if(loopCount >= MAX_PASSES) {
        throw logic_error("Number of optimization passes exceded maximum");
    } else {
        return loopCount > 1;
    }
}