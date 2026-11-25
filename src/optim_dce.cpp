#include <string>
#include <vector>
#include <print>
#include <map>

#include "cfg.h"
#include "dominance.h"
#include "liveness.h"
#include "optimization.h"

using namespace std;

bool optimDCE(CFG* cfg) {
    Dominance postDominance = computeDominance(cfg, false);
    size_t numBlocks = cfg->blocks.size();
    size_t numRegs = cfg->symbolTable.regCount;
    
    // Identify root blocks and where every register is defined
    vector<int> definedIn(numRegs, -1);
    vector<int> roots;
    for(size_t b = 0; b < numBlocks; b++) {
        CFGBlock& block = cfg->blocks[b];
        for(size_t p = 0; p < block.phis.size(); p++) {
            CFGPhi& phi = block.phis[p];
            definedIn[phi.dest] = b;
        }
        for(size_t i = 0; i < block.instrs.size(); i++) {
            CFGInstr& instr = block.instrs[i];
            definedIn[instr.dest] = b;
        }
        CFGTerminator& term = block.terminator;
        if(term.type == CFGTerminatorType::Return) {
            roots.push_back(b);
        }
    }
    
    // Mark used regs and blocks
    BitSet usedRegs(numRegs);
    BitSet usedBlocks(numBlocks);
    BitSet usedBranches(numBlocks);
    for(int root : roots) {
        usedBlocks.add(root);
    }
    for(size_t p = 0; p < cfg->symbolTable.paramCount; p++) {
        usedRegs.add(p);
    }
    vector<int> blocksToIterate = roots;
    while(!blocksToIterate.empty()) {
        // get next block to mark
        int b = blocksToIterate.back();
        blocksToIterate.pop_back();
        CFGBlock& block = cfg->blocks[b];

        // If block is return mark its value used
        //     branches handled when the corresponding block is added to worklist
        CFGTerminator& term = block.terminator;
        if(term.type == CFGTerminatorType::Return && term.value.type == CFGOperandType::Reg) {
            bool newReg = usedRegs.add(term.value.value);
            int defBlock = definedIn[term.value.value];
            if(defBlock != -1 && (!usedBlocks.contains(defBlock) || newReg)) {
                usedBlocks.add(defBlock);
                blocksToIterate.push_back(defBlock);
            }
        }

        // accumulate used regs 
        vector<int> currentBlockUsedRegs;
        BitSet currentBlockNewUsedRegs(numRegs);
        for(size_t i = block.instrs.size(); i-- > 0;) {
            CFGInstr& instr = block.instrs[i];
            if(usedRegs.contains(instr.dest)) {
                for(int r : instr.getUsedRegs()) {
                    bool newReg = usedRegs.add(r);
                    if(newReg) {
                        currentBlockNewUsedRegs.add(r);
                    }
                    currentBlockUsedRegs.push_back(r);
                }
            }
        }
        for(size_t p = block.phis.size(); p-- > 0;) {
            CFGPhi& phi = block.phis[p];
            if(usedRegs.contains(phi.dest)) {
                for(const auto& [incomingBlock, operand] : phi.incoming) {
                    if(!usedBlocks.contains(incomingBlock)) {
                        usedBlocks.add(incomingBlock);
                        blocksToIterate.push_back(incomingBlock);
                    }
                    if(operand.type == CFGOperandType::Reg) {
                        bool newReg = usedRegs.add(operand.value);
                        if(newReg) {
                            currentBlockNewUsedRegs.add(operand.value);
                        }
                        currentBlockUsedRegs.push_back(operand.value);
                    }
                } 
            }
        }

        // add blocks that write to used regs - data dependencies
        for(int reg : currentBlockUsedRegs) {
            int definingBlock = definedIn[reg];
            if(definingBlock != -1 && (!usedBlocks.contains(definingBlock) || currentBlockNewUsedRegs.contains(reg))) {
                blocksToIterate.push_back(definingBlock);
                usedBlocks.add(definingBlock);
            }
        }

        // add control dependencies
        for(size_t pDomF = 0; pDomF < numBlocks; pDomF++) {
            if(postDominance.domF[b].contains(pDomF)) {
                if(!usedBlocks.contains(pDomF)) {
                    blocksToIterate.push_back(pDomF);
                    usedBlocks.add(pDomF);
                }
                CFGBlock& pDomFBlock = cfg->blocks[pDomF];
                CFGTerminator& pDomFTerm = pDomFBlock.terminator;
                if(pDomFTerm.type == CFGTerminatorType::Branch) {
                    usedBranches.add(pDomF);
                    if(pDomFTerm.value.type == CFGOperandType::Reg) {
                        bool newReg = usedRegs.add(pDomFTerm.value.value);
                        int definingBlock = definedIn[pDomFTerm.value.value];
                        if(definingBlock != -1 && (!usedBlocks.contains(definingBlock) || newReg)) {
                            blocksToIterate.push_back(definingBlock);
                            usedBlocks.add(definingBlock);
                        }
                    }
                }
            }
        }
    }

    bool changed = false;

    // Sweep the cfg removing unused varaibles
    for(size_t b = 0; b < numBlocks; b++) {
        CFGBlock& block = cfg->blocks[b];
        
        // delete dead phis
        size_t livePhiPtr = 0;
        for(size_t p = 0; p < block.phis.size(); p++) {
            CFGPhi& phi = block.phis[p];
            if(usedRegs.contains(phi.dest)) {
                if(livePhiPtr != p) {
                    block.phis[livePhiPtr] = phi;
                }
                livePhiPtr++;
            }
        }
        changed |= block.phis.size() != livePhiPtr;
        block.phis.erase(block.phis.begin() + livePhiPtr, block.phis.end());

        // delete dead instrs
        size_t liveInstrPtr = 0;
        for(size_t i = 0; i < block.instrs.size(); i++) {
            CFGInstr& instr = block.instrs[i];
            if(usedRegs.contains(instr.dest)) {
                if(liveInstrPtr != i) {
                    block.instrs[liveInstrPtr] = instr;
                }
                liveInstrPtr++;
            }
        }
        changed |= block.instrs.size() != liveInstrPtr;
        block.instrs.erase(block.instrs.begin() + liveInstrPtr, block.instrs.end());
    }

    // overwrite unused branches
    for(size_t b = 0; b < numBlocks; b++) {
        CFGBlock& block = cfg->blocks[b];
        CFGTerminator& term = block.terminator;
        if(!usedBranches.contains(b)) {
            int targetBlock = postDominance.iDom[b];
            while(targetBlock != -1 && !usedBlocks.contains(targetBlock)) {
                targetBlock = postDominance.iDom[targetBlock];
            }
            if(targetBlock != -1) {
                if(block.succs.size() != 1 || block.succs[0] != targetBlock) {
                    vector<int> oldSuccs = block.succs;
                    for(int succ : oldSuccs) {
                        cfg->removeEdge(b, succ);
                    }
                    cfg->addEdge(b, targetBlock);
                    term.type = CFGTerminatorType::Jump;
                    term.value.type = CFGOperandType::None;
                    changed = true;
                }
            }
        }
    }

    return changed;
}