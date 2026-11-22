#pragma once

#include "cfg.h"

using namespace std;

void optimDCE(CFG* cfg);

void compressBlocks(CFG* cfg);
void compressRegs(CFG* cfg);
void optimize(CFG* cfg);