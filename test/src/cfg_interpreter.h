#pragma once

#include <string>
#include <fstream>
#include <vector>
#include <print>
#include <map>

#include "cfg.h"
#include "liveness.h"

struct InterpreterResult {
    int result;
    int steps = 0;
};

InterpreterResult interpretCFG(CFG* cfg, vector<int>& parameters, bool testLiveness=false);