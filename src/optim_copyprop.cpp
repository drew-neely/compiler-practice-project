#include <string>
#include <print>

#include "optimization.h"
#include "dominance.h"
#include "cfg.h"

using namespace std;

bool optimCopyProp(CFG* cfg) {
    size_t numBlocks = cfg->blocks.size();
    DominatorTree domTree(cfg);

    map<int, CFGOperand> copies; // key is copy of value

    vector<int> worklist = {0};
    while(!worklist.empty()) {
        int blockId = worklist.back();
        worklist.pop_back();
        CFGBlock& block = cfg->blocks[blockId];
        for(size_t i = 0; i < block.instrs.size(); i++) {
            CFGInstr& instr = block.instrs[i];
            if(instr.type == CFGInstrType::Copy) {
                if(instr.lhs.type == CFGOperandType::Reg && copies.contains(instr.lhs.value)) {
                    copies[instr.dest] = copies[instr.lhs.value];
                } else {
                    copies[instr.dest] = instr.lhs;
                }
            }
        }
        worklist.append_range(domTree.children[blockId]);
    }

    bool changed = false;
    for(size_t b = 0; b < numBlocks; b++) {
        CFGBlock& block = cfg->blocks[b];
        for(size_t p = 0; p < block.phis.size(); p++) {
            CFGPhi& phi = block.phis[p];
            for(auto& [predId, operand] : phi.incoming) {
                if(operand.type == CFGOperandType::Reg && copies.contains(operand.value)) {
                    phi.incoming[predId] = copies[operand.value];
                    changed = true;
                }
            }
        }

        for(size_t i = 0; i < block.instrs.size(); i++) {
            CFGInstr& instr = block.instrs[i];
            if(instr.lhs.type == CFGOperandType::Reg && copies.contains(instr.lhs.value)) {
                instr.lhs = copies[instr.lhs.value];
                changed = true;
            }
            if(instr.rhs.type == CFGOperandType::Reg && copies.contains(instr.rhs.value)) {
                instr.rhs = copies[instr.rhs.value];
                changed = true;
            }
        }

        CFGTerminator& term = block.terminator;
        if(term.type == CFGTerminatorType::Branch || term.type == CFGTerminatorType::Return) {
            if(term.value.type == CFGOperandType::Reg && copies.contains(term.value.value)) {
                term.value = copies[term.value.value];
                changed = true;
            }
        }
    }

    return changed;
}