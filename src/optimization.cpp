#include <string>
#include <print>

#include "optimization.h"
#include "bitset.h"
#include "cfg.h"

using namespace std;

void compressBlocks(CFG* cfg) {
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
}

void compressRegs(CFG* cfg) {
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
}

void optimize(CFG* cfg) {
    optimDCE(cfg);
    compressRegs(cfg);
    compressBlocks(cfg);
}