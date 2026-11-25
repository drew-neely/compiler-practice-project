#pragma once

#include <string>
#include <fstream>
#include <vector>
#include <print>
#include <map>

#include "parser.h"

using namespace std;

enum class CFGOperandType {None, Reg, Imm};

struct CFGOperand {
    CFGOperandType type = CFGOperandType::None;
    int value = -1;

    CFGOperand() {}
    CFGOperand(CFGOperandType type, int value) : type(type), value(value) {}

    bool operator==(const CFGOperand& other) const {
        if(other.type != type) {
            return false;
        }
        switch(type) {
            case CFGOperandType::Reg  : return value == other.value;
            case CFGOperandType::Imm  : return value == other.value;
            case CFGOperandType::None : return true;
        }
    }

    string toString() const {
        switch(type) {
            case CFGOperandType::Reg  : return string("r") + to_string(value);
            case CFGOperandType::Imm  : return to_string(value);
            case CFGOperandType::None : return "NONE";
        }
    }
};

struct CFGPhi {
    int dest = -1;
    map<int, CFGOperand> incoming;

    CFGPhi() {}
    CFGPhi(int dest) : dest(dest) {}

    vector<int> getUsedRegs() {
        vector<int> used;
        for(const auto& [_, operand] : incoming) {
            if(operand.type == CFGOperandType::Reg) {
                used.push_back(operand.value);
            }
        }
        return used;
    }

    string toString() const {
        string res = string() + "phi r" + to_string(dest) + " ";
        bool first = true;
        for(const auto& [predId, operand] : incoming) {
            if(first) {
                first = false;
            } else {
                res += ", ";
            }
            res += string() + "[B" + to_string(predId) + ", " + operand.toString() + "]";
        }
        return res;
    }
};

enum class CFGInstrType {None, Copy, Add, Sub, Mul, Div, Mod, LT, 
                         GT, LTEQ, GTEQ, EQ};

struct CFGInstr {
    CFGInstrType type = CFGInstrType::None;
    int dest = -1;
    CFGOperand lhs = CFGOperand();
    CFGOperand rhs = CFGOperand();
    int line = -1;

    CFGInstr(CFGInstrType type, int dest, CFGOperand lhs, CFGOperand rhs, int line) :
        type(type), dest(dest), lhs(lhs), rhs(rhs), line(line) {}
    CFGInstr(CFGInstrType type, int dest, CFGOperand lhs, int line) :
        type(type), dest(dest), lhs(lhs), line(line) {}

    vector<int> getUsedRegs() {
        vector<int> used;
        if(lhs.type == CFGOperandType::Reg) {
            used.push_back(lhs.value);
        }
        if(rhs.type == CFGOperandType::Reg) {
            used.push_back(rhs.value);
        }
        return used;
    }
    
    string toString() const {
        string opStr;
        switch(type) {
            case CFGInstrType::Copy : opStr = ""    ; break;
            case CFGInstrType::Add  : opStr = "+"   ; break;
            case CFGInstrType::Sub  : opStr = "-"   ; break;
            case CFGInstrType::Mul  : opStr = "*"   ; break;
            case CFGInstrType::Div  : opStr = "/"   ; break;
            case CFGInstrType::Mod  : opStr = "%"   ; break;
            case CFGInstrType::LT   : opStr = "<"   ; break;
            case CFGInstrType::GT   : opStr = ">"   ; break;
            case CFGInstrType::LTEQ : opStr = "<="  ; break;
            case CFGInstrType::GTEQ : opStr = ">="  ; break;
            case CFGInstrType::EQ   : opStr = "=="  ; break;
            case CFGInstrType::None : opStr = "NONE"; break;
        }
        string res = "r";
        res += to_string(dest);
        res += " = ";
        res += lhs.toString();
        if(type != CFGInstrType::Copy) {
            res += " ";
            res += opStr;
            res += " ";
            res += rhs.toString();
        }
        res += ";";
        return res;
    }
};

enum class CFGTerminatorType {None, Jump, Branch, Return};

struct CFGTerminator {
    CFGTerminatorType type = CFGTerminatorType::None;
    CFGOperand value = CFGOperand(); // Jump: unused, Branch: condition, Return: return value

    CFGTerminator() {}
    CFGTerminator(CFGTerminatorType type, CFGOperand value) : type(type), value(value) {}
    CFGTerminator(CFGTerminatorType type) : type(type) {}

    vector<int> getUsedRegs() {
        vector<int> used;

        if((type == CFGTerminatorType::Branch || type == CFGTerminatorType::Return) 
                && value.type == CFGOperandType::Reg) {
            used.push_back(value.value);
        }
        return used;
    }

    string toString() const {
        switch(type) {
            case CFGTerminatorType::Jump   : return string("Jump");
            case CFGTerminatorType::Branch : return string("If ") + value.toString();
            case CFGTerminatorType::Return : return string("Return ") + value.toString();
            case CFGTerminatorType::None : return string("NONE");
        }
    }
};

struct CFGBlock {
    int id;
    vector<CFGPhi> phis;
    vector<CFGInstr> instrs;
    CFGTerminator terminator = CFGTerminator();
    
    vector<int> succs; // Jump : [target], Branch : [<true>, <false>] , Return : []
    vector<int> preds;

    CFGBlock(int id) : id(id) {}

    void addInstr(CFGInstr instr) {
        instrs.push_back(instr);
    }

    string toString() const {
        string nameStr = string("B") + to_string(id);
        string phisStr;
        for(size_t i = 0; i < phis.size(); i++) {
            phisStr += "\t" + phis[i].toString() + ((i < phis.size() - 1)? "\n" : "");
        }
        string instrsStr = "";
        for(size_t i = 0; i < instrs.size(); i++) {
            instrsStr += "\t" + instrs[i].toString() + ((i < instrs.size() - 1)? "\n" : "");
        }
        string termString = terminator.toString();
        string succsStr = "[";
        for(size_t i = 0; i < succs.size(); i++) {
            succsStr += string("B") + to_string(succs[i]) + ((i < succs.size() - 1)? ", " : "");
        }
        succsStr += "]";
        return nameStr + ":\n" + phisStr + "\n" + instrsStr + "\n\t" + termString + "\n\t" + succsStr;
    }
};

struct CFGSymbolTable {
    size_t regCount = 0;
    size_t paramCount = 0;

    int getReg() {
        return regCount++;
    }
    
    int getParam() {
        if(paramCount != regCount) {
            throw logic_error("Attempting to add paramter after a non-parameter has been added");
        }
        paramCount++;
        return regCount++;
    }
};

struct CFG {
    vector<CFGBlock> blocks; // root is always the first block in blocks
    CFGSymbolTable symbolTable = CFGSymbolTable();

    void addEdge(size_t blockA, size_t blockB) {
        auto forwardIdx = std::find(blocks[blockA].succs.begin(), blocks[blockA].succs.end(), blockB);
        auto backIdx    = std::find(blocks[blockB].preds.begin(), blocks[blockB].preds.end(), blockA);
        if(forwardIdx == blocks[blockA].succs.end()) {
            blocks[blockA].succs.push_back(blockB);
        }
        if(backIdx == blocks[blockB].preds.end()) {
            blocks[blockB].preds.push_back(blockA);
        }
    }

    void removeEdge(size_t blockA, size_t blockB) {
        erase(blocks[blockA].succs, blockB);
        erase(blocks[blockB].preds, blockA);
    }

    string toString() const {
        string res = "";
        for(size_t i = 0; i < blocks.size(); i++) {
            res += blocks[i].toString() + "\n";
        }
        return res;
    }
};

CFG* lower(ASTNode* ast);