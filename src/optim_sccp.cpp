#include <string>
#include <vector>
#include <set>
#include <print>

#include "optimization.h"
#include "bitset.h"
#include "bitset.h"
#include "cfg.h"

using namespace std;

enum class LatticeType { Unknown, Constant, Variable };

struct LatticeValue {
    LatticeType type;
    int value;

    LatticeValue() : type(LatticeType::Unknown) {}
    LatticeValue(LatticeType type) : type(type) {}
    LatticeValue(int value) : type(LatticeType::Constant), value(value) {}

    bool operator==(const LatticeValue& other) const {
        return type == other.type && (type != LatticeType::Constant || value == other.value);
    }

    LatticeValue meet(LatticeValue other) {
        if(type == LatticeType::Variable || other.type == LatticeType::Variable) {
            return LatticeValue(LatticeType::Variable);
        } else if(type == LatticeType::Unknown) {
            return other;
        } else if(other.type == LatticeType::Unknown) {
            return *this;
        } else { // both constant
            if(value == other.value) {
                return LatticeValue(value);
            } else {
                return LatticeValue(LatticeType::Variable);
            }
        }
    }

    LatticeValue apply(LatticeValue other, CFGInstrType op) {
        if(type == LatticeType::Constant && other.type == LatticeType::Constant) {
            // evaluate (constant, constant) to constant
            switch(op) {
                case CFGInstrType::Add  : return LatticeValue(value +  other.value);
                case CFGInstrType::Sub  : return LatticeValue(value -  other.value);
                case CFGInstrType::Mul  : return LatticeValue(value *  other.value);
                case CFGInstrType::Div  : return LatticeValue(value /  other.value);
                case CFGInstrType::Mod  : return LatticeValue(value %  other.value);
                case CFGInstrType::LT   : return LatticeValue(value <  other.value);
                case CFGInstrType::GT   : return LatticeValue(value >  other.value);
                case CFGInstrType::LTEQ : return LatticeValue(value <= other.value);
                case CFGInstrType::GTEQ : return LatticeValue(value >= other.value);
                case CFGInstrType::EQ   : return LatticeValue(value == other.value);
                case CFGInstrType::Copy : 
                case CFGInstrType::None : 
                default: throw logic_error("Unexpected instruction type in attempt to meet sccp lattice values");
            }
        } else if(other.type == LatticeType::Constant) {
            // check for absorbing cases where 
            if(op == CFGInstrType::Mul && other.value == 0) {
                return LatticeValue(0);
            } else if(op == CFGInstrType::Mod && (other.value == 1 || other.value == -1)) {
                return LatticeValue(0);
            } else {
                return LatticeValue(type);
            }
        } else if(type == LatticeType::Constant) {
            if(op == CFGInstrType::Mul && value == 0) {
                return LatticeValue(0);
            } else if((op == CFGInstrType::Mod || op == CFGInstrType::Div) && value == 0) {
                return LatticeValue(0);
            } else {
                return LatticeValue(other.type);
            }
        } else if(type == LatticeType::Variable || other.type == LatticeType::Variable) {
            return LatticeValue(LatticeType::Variable);
        } else {
            return LatticeValue(LatticeType::Unknown);
        }
    }

    string toString() {
        switch(type) {
            case LatticeType::Unknown  : return "U";
            case LatticeType::Constant : return to_string(value);
            case LatticeType::Variable : return "V";
        }
    }
};

LatticeValue valueFromInstr(CFGInstr instr, vector<LatticeValue>& defs) {
    switch(instr.type) {
        case CFGInstrType::Copy : 
            if(instr.lhs.type == CFGOperandType::Reg) {
                return defs[instr.lhs.value];
            } else if(instr.lhs.type == CFGOperandType::Imm) {
                return LatticeValue(instr.lhs.value);
            } else {
                throw logic_error("Unexpected operand type in sccp attempt to get lhs of instr");
            }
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
            {
                LatticeValue lhsVal;
                if(instr.lhs.type == CFGOperandType::Reg) {
                    lhsVal = defs[instr.lhs.value];
                } else if(instr.lhs.type == CFGOperandType::Imm) {
                    lhsVal = LatticeValue(instr.lhs.value);
                } else {
                    throw logic_error("Unexpected operand type in sccp attempt to get lhs of instr");
                }
                LatticeValue rhsVal;
                if(instr.rhs.type == CFGOperandType::Reg) {
                    rhsVal = defs[instr.rhs.value];
                } else if(instr.rhs.type == CFGOperandType::Imm) {
                    rhsVal = LatticeValue(instr.rhs.value);
                } else {
                    throw logic_error("Unexpected operand type in sccp attempt to get rhs of instr");
                }
                return lhsVal.apply(rhsVal, instr.type);
            }
        case CFGInstrType::None : throw logic_error("Unexpected None type instruction in attempt to merge sccp lattice defs");
        default: throw logic_error("Unexpected instruction type in attempt to merge sccp lattice defs");
    }
}

bool optimSCCP(CFG* cfg) {
    size_t numBlocks = cfg->blocks.size();
    size_t numParam = cfg->symbolTable.paramCount;
    size_t numRegs = cfg->symbolTable.regCount;

    // build list of blocks which reference each reg
    vector<set<int>> refsToReg(numRegs);
    for(size_t b = 0; b < numBlocks; b++) { 
        CFGBlock& block = cfg->blocks[b];
        for(CFGPhi& phi : block.phis) {
            for(int r : phi.getUsedRegs()) {
                refsToReg[r].insert(b);
            }
        }
        for(CFGInstr& instr : block.instrs) {
            for(int r : instr.getUsedRegs()) {
                refsToReg[r].insert(b);
            }
        }
        CFGTerminator& term = block.terminator;
        for(int r : term.getUsedRegs()) {
            refsToReg[r].insert(b);
        }
    }

    // declare vars to track reg state and liveness of edges
    vector<LatticeValue> lattice(numRegs);
    for(size_t p = 0; p < numParam; p++) {
        lattice[p].type = LatticeType::Variable;
    }
    vector<set<int>> liveSuccEdges(numBlocks); // liveSuccEdges[i] is set of live edges coming out of i

    // sound approximate cfg
    BitSet inWorklist(numBlocks);
    vector<int> worklist = {0};
    inWorklist.add(0);
    while(!worklist.empty()) {
        int blockId = worklist.back();
        worklist.pop_back();
        inWorklist.remove(blockId);
        CFGBlock& block = cfg->blocks[blockId];

        // iterate phis
        for(CFGPhi& phi : block.phis) {
            LatticeValue newPhiLatVal;
            for(const auto& [inBlock, operand] : phi.incoming) {
                if(liveSuccEdges[inBlock].contains(blockId)) { // only process values on reachable edges
                    LatticeValue operandLatVal; 
                    if(operand.type == CFGOperandType::Reg) {
                        operandLatVal = lattice[operand.value];
                    } else if(operand.type == CFGOperandType::Imm) {
                        operandLatVal = LatticeValue(operand.value);
                    } else {
                        throw logic_error("Found unexpected type of operand in phi during sccp");
                    }
                    newPhiLatVal = newPhiLatVal.meet(operandLatVal);
                }
            }
            if(lattice[phi.dest] != newPhiLatVal) {
                lattice[phi.dest] = newPhiLatVal;
                for(int refBlock : refsToReg[phi.dest]) {
                    if(!inWorklist.contains(refBlock)) {
                        worklist.push_back(refBlock);
                    }
                }
            }
        }

        // iterate instructions
        for(CFGInstr& instr : block.instrs) {
            LatticeValue newInstrLatVal = valueFromInstr(instr, lattice);
            if(lattice[instr.dest] != newInstrLatVal) {
                lattice[instr.dest] = newInstrLatVal;
                for(int refBlock : refsToReg[instr.dest]) {
                    if(!inWorklist.contains(refBlock)) {
                        worklist.push_back(refBlock);
                    }
                }
            }
        }

        CFGTerminator& term = block.terminator;
        switch (term.type)
        {
            case CFGTerminatorType::Jump:
                {
                    bool newEdge = liveSuccEdges[blockId].insert(block.succs[0]).second;
                    if(newEdge && !inWorklist.contains(block.succs[0])) {
                        worklist.push_back(block.succs[0]);
                    }
                }
                break;
            case CFGTerminatorType::Branch:
                {
                    LatticeValue condLatVal;
                    if(term.value.type == CFGOperandType::Imm) {
                        condLatVal = LatticeValue(term.value.value);
                    } else if(term.value.type == CFGOperandType::Reg) {
                        condLatVal = lattice[term.value.value];
                    } else {
                        throw logic_error("Unexpected conditional type in branch instr in sccp eval");
                    }
                    if(condLatVal.type == LatticeType::Constant) {
                        // conditional is constant - pick the path
                        if(condLatVal.value) {
                            bool newEdge = liveSuccEdges[blockId].insert(block.succs[0]).second;
                            if(newEdge && !inWorklist.contains(block.succs[0])) {
                                worklist.push_back(block.succs[0]);
                            }
                        } else {
                            bool newEdge = liveSuccEdges[blockId].insert(block.succs[1]).second;
                            if(newEdge && !inWorklist.contains(block.succs[1])) {
                                worklist.push_back(block.succs[1]);
                            }
                        }
                    } else if(condLatVal.type == LatticeType::Variable) {
                        bool newEdge = liveSuccEdges[blockId].insert(block.succs[0]).second;
                        if(newEdge && !inWorklist.contains(block.succs[0])) {
                            worklist.push_back(block.succs[0]);
                        }
                        newEdge = liveSuccEdges[blockId].insert(block.succs[1]).second;
                        if(newEdge && !inWorklist.contains(block.succs[1])) {
                            worklist.push_back(block.succs[1]);
                        }
                    } else {
                        // Do nothing on Uknown condition
                    }
                }
                break;
            case CFGTerminatorType::Return:
                break;
            case CFGTerminatorType::None:
            default:
                throw logic_error("Unexpected terminator type in sccp eval");
        }
    }

    // Sweep cfg updating regs references to constants as possible
    // (other opts will remove the resultant dead code)
    bool changed = false;
    for(size_t b = 0; b < cfg->blocks.size(); b++) {
        CFGBlock& block = cfg->blocks[b];
        for(size_t p = 0; p < block.phis.size(); p ++) {
            CFGPhi& phi = block.phis[p];
            for(auto& [_, operand] : phi.incoming) {
                if(operand.type == CFGOperandType::Reg) {
                    if(lattice[operand.value].type == LatticeType::Constant) {
                        operand.type = CFGOperandType::Imm;
                        operand.value = lattice[operand.value].value;
                        changed = true;
                    }
                }
            }
        }
        for(size_t i = 0; i < block.instrs.size(); i++) {
            CFGInstr& instr = block.instrs[i];
            if(instr.lhs.type == CFGOperandType::Reg) {
                if(lattice[instr.lhs.value].type == LatticeType::Constant) {
                    instr.lhs.type = CFGOperandType::Imm;
                    instr.lhs.value = lattice[instr.lhs.value].value;
                    changed = true;
                }
            }
            if(instr.rhs.type == CFGOperandType::Reg) {
                if(lattice[instr.rhs.value].type == LatticeType::Constant) {
                    instr.rhs.type = CFGOperandType::Imm;
                    instr.rhs.value = lattice[instr.rhs.value].value;
                    changed = true;
                }
            }
        }
        CFGTerminator& term = block.terminator;
        if(term.value.type == CFGOperandType::Reg) {
            if(lattice[term.value.value].type == LatticeType::Constant) {
                term.value.type = CFGOperandType::Imm;
                term.value.value = lattice[term.value.value].value;
                changed = true;
            }
        }
    }

    return changed;
}