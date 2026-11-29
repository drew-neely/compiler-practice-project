#include <string>
#include <vector>
#include <set>
#include <print>

#include "optimization.h"
#include "bitset.h"
#include "dominance.h"
#include "bitset.h"
#include "cfg.h"

using namespace std;

// Search backwards over predecessors to find blocks in loop
// may not be able to build the entire loop in one pass if there are multiple back edges
// precondition: loopHeadId dominates loopTaidId and there is an edge from loopTail to loopHead
void findLoopBody(CFG* cfg, int loopHeadId, int loopTailId, set<int>& loopBody) {
    loopBody.insert(loopHeadId);
    BitSet visited(cfg->blocks.size()); // track visited blocks to gurantee termination for nested loops
    vector<int> toIterate = {loopTailId};
    while(!toIterate.empty()) {
        int currentBlockId = toIterate.back();
        CFGBlock& block = cfg->blocks[currentBlockId];
        visited.add(currentBlockId);
        toIterate.pop_back();
        loopBody.insert(currentBlockId);
        if(currentBlockId != loopHeadId) { // for self loops (ie. head==tail), don't walk backwards
            for(int pred : block.preds) {
                if(pred != loopHeadId && !visited.contains(pred)) {
                    toIterate.push_back(pred);
                }
            }
        }
    }

}

// inserts an empty block as predecessor to specified block
// returns the blockid of the new block
int insertHeaderBlock(CFG* cfg, int blockId, set<int>& loopBlocks) {
    int headerBlockId = cfg->blocks.size();
    cfg->blocks.emplace_back(headerBlockId);
    CFGBlock& block = cfg->blocks[blockId];
    CFGBlock& headerBlock = cfg->blocks[headerBlockId];
    vector<int> preds = block.preds;
    for(int pred : preds) {
        CFGBlock& predBlock = cfg->blocks[pred];
        if(!loopBlocks.contains(pred)) {
            for(size_t s = 0; s < predBlock.succs.size(); s++) {
                if(predBlock.succs[s] == blockId) {
                    predBlock.succs[s] = headerBlockId;
                }
            }
            erase(block.preds, pred);
            headerBlock.preds.push_back(pred);
        }
    }
    block.preds.push_back(headerBlockId);
    headerBlock.terminator.type = CFGTerminatorType::Jump;
    headerBlock.succs = {blockId};
    set<int> replacePhiIncomingBlock = set<int>(headerBlock.preds.begin(), headerBlock.preds.end());
    for(size_t p = 0; p < block.phis.size(); p++) {
        CFGPhi& phi = block.phis[p];
        map<int, CFGOperand> newIncoming;
        for(const auto& [inBlockId, operand] : phi.incoming) {
            if(replacePhiIncomingBlock.contains(inBlockId)) {
                newIncoming[headerBlockId] = operand;
            } else {
                newIncoming[inBlockId] = operand;
            }
        }
        phi.incoming = newIncoming;
    }
    return headerBlockId;
}

bool optimLICM(CFG* cfg) {
    Dominance dominance = computeDominance(cfg);
    size_t numRegs = cfg->symbolTable.regCount;

    // identify all the loop headers and bodies
    BitSet visitedBlocks(cfg->blocks.size());
    vector<int> blocksToIter = {0};
    map<int, set<int>> loops; // key is block id of the head of the loop
    while(blocksToIter.size() != 0) {
        int currentBlockId = blocksToIter.back();
        blocksToIter.pop_back();
        CFGBlock& block = cfg->blocks[currentBlockId];
        if(!visitedBlocks.contains(currentBlockId)) {
            visitedBlocks.add(currentBlockId);
            for(int succ : block.succs) {
                if(dominance.dom[currentBlockId].contains(succ)) {
                    // this edge represents a loop
                    if(!loops.contains(succ)) {
                        loops[succ] = set<int>();
                    }
                    findLoopBody(cfg, succ, currentBlockId, loops[succ]);
                }
                blocksToIter.push_back(succ);
            }
        }
    }
    
    // println("Loops {}", loops);
    
    // sort loops by size
    vector<int> loopHeaders;
    for(const auto& [head, _] : loops) {
        loopHeaders.push_back(head);
    }
    sort(loopHeaders.begin(), loopHeaders.end(), [&loops](int a, int b) {
        return loops[a].size() < loops[b].size();
    });
    
    
    // map every registers defining block
    vector<int> definedIn(numRegs, -1);
    BitSet phiDefinedRegs(numRegs); // for reg r, 0 if r is defined by instr, 1 if r is defined by phi
    vector<int> roots;
    for(size_t b = 0; b < cfg->blocks.size(); b++) {
        CFGBlock& block = cfg->blocks[b];
        for(size_t p = 0; p < block.phis.size(); p++) {
            CFGPhi& phi = block.phis[p];
            phiDefinedRegs.add(phi.dest);
            definedIn[phi.dest] = b;
        }
        for(size_t i = 0; i < block.instrs.size(); i++) {
            CFGInstr& instr = block.instrs[i];
            definedIn[instr.dest] = b;
        }
    }
    
    // println("definedIn: {}", definedIn);
    // println("phi regs : {}", phiDefinedRegs.toString());

    // iterate loops from inner loop to outer loop searching for invariants to hoist
    // iterating from loop with least to most blocks ensures every inner loop is
    // handled before every loop containing it - tinyc has no multiple entry loops
    bool changed = false;
    for(int loopHeaderId : loopHeaders) {
        map<int, set<int>> invariantsInBlock; // indexed by block, value is invariant set of instruction id 
        vector<int> worklist = {loopHeaderId};
        BitSet visited(cfg->blocks.size());
        set<int> invariantRegs; // regs whose values do not depend on anything in the loop
        map<int, set<int>> invariantInstrId; // keyed by blockid, value is set of instr id 
        vector<CFGInstr> invariantInstrs;
        while(!worklist.empty()) {
            int currentBlockId = worklist.back();
            worklist.pop_back();
            if(visited.contains(currentBlockId)) {
                continue;
            } else {
                visited.add(currentBlockId);
            }
            CFGBlock& block = cfg->blocks[currentBlockId];
            for(size_t i = 0; i < block.instrs.size(); i++) {
                CFGInstr& instr = block.instrs[i];
                bool isInvariant = true;
                for(int usedReg : instr.getUsedRegs()) {
                    bool regIsPhiDefined = phiDefinedRegs.contains(usedReg);
                    bool regIsDefinedInLoop = loops[loopHeaderId].contains(definedIn[usedReg]);
                    bool regIsInvariant = invariantRegs.contains(usedReg);
                    if((regIsDefinedInLoop && regIsPhiDefined) || (regIsDefinedInLoop && !regIsInvariant)) {
                        isInvariant = false;
                        break;
                    }
                }
                if(isInvariant) {
                    invariantRegs.insert(instr.dest);
                    if(!invariantInstrId.contains(currentBlockId)) {
                        invariantInstrId[currentBlockId] = set<int>();
                    }
                    invariantInstrId[currentBlockId].insert(i);
                    invariantInstrs.push_back(instr);
                }
            }
            for(int succ : block.succs) {
                if(!visited.contains(succ) && loops[loopHeaderId].contains(succ)) {
                    worklist.push_back(succ);
                }
            }
        }
        // println("invariant regs in B{} : {}", loopHeaderId, invariantRegs);

        // Hoist defintions of invariant regs outside of loop
        if(!invariantRegs.empty()) {
            int preheaderId = insertHeaderBlock(cfg, loopHeaderId, loops[loopHeaderId]);
            CFGBlock& preheaderBlock = cfg->blocks[preheaderId];
            preheaderBlock.instrs = invariantInstrs;
            for(const auto& [blockId, instrIds] : invariantInstrId) {
                CFGBlock& block = cfg->blocks[blockId];
                size_t liveInstrPtr = 0;
                for(size_t i = 0; i < block.instrs.size(); i++) {
                    if(!instrIds.contains(i)) {
                        if(liveInstrPtr != i) {
                            block.instrs[liveInstrPtr] = block.instrs[i];
                        }
                        liveInstrPtr++;
                    }
                }
                block.instrs.erase(block.instrs.begin() + liveInstrPtr, block.instrs.end());
            }
            for(auto& [header, loopBlocks] : loops) {
                if(header != loopHeaderId && loopBlocks.contains(loopHeaderId)) {
                    loopBlocks.insert(preheaderId);
                }
            }
            changed = true;
        }
    }

    return changed;
}
