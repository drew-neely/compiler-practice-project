#include <print>
#include <string>
#include <fstream>
#include <sstream>
#include <vector>

#include "lexer.h"
#include "parser.h"
#include "cfg.h"
#include "liveness.h"
#include "dominance.h"
#include "ssa.h"
#include "optimization.h"

using namespace std;


int main(int argc, char *argv[]) {
    
    srand(0x08192026);

    if(argc != 2) {
        println(stderr, "Error: Wrong number of arguments - expected 1 arg <filename>");
        return 1;
    }
    ifstream file(argv[1]);
    if (!file.is_open()) {
        std::println(stderr, "Error: Could not open file '{}'", argv[1]);
        return 1;
    }

    ostringstream buffer;
    buffer << file.rdbuf();
    string programStr = buffer.str();

    vector<LexToken> tokens = lex(programStr);

    println("Tokens:");
    for(size_t i = 0; i < tokens.size(); i++) {
        println("{}", tokens[i].toString());
    }

    ASTNode* ast = parse(tokens);
    println("AST:\n{}", ast->toString());

    CFG* cfg = lower(ast);
    println("CFG:\n{}", cfg->toString());

    Liveness liveness = computeLiveness(cfg);
    println("Liveness Analysis CFG:\n{}", liveness.toString());

    Dominance dominance = computeDominance(cfg);
    println("Dominance Analysis:\n{}", dominance.toString());

    toSSA(cfg);
    println("SSA:\n{}", cfg->toString());
    verifySSA(cfg);

    liveness = computeLiveness(cfg);
    println("Liveness Analysis SSA:\n{}", liveness.toString());

    optimize(cfg);
    println("Optimized SSA:\n{}", cfg->toString());
    verifySSA(cfg);
}