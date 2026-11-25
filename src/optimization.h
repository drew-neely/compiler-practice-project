#pragma once

#include "cfg.h"

using namespace std;

#define MAX_PASSES 5000

bool optimDCE(CFG* cfg);

bool compressBlocks(CFG* cfg);
bool compressRegs(CFG* cfg);
bool simplify(CFG* cfg);
bool optimize(CFG* cfg);