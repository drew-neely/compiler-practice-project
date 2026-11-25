#include <vector>
#include <set>
#include <print>

#include "dominance.h"
#include "cfg.h"
#include "bitset.h"

struct FlowGraph {
    set<int> roots;
    size_t numBlocks;
    vector<set<int>> children;
    vector<set<int>> parents;

    FlowGraph(size_t numBlocks) : numBlocks(numBlocks), children(numBlocks), parents(numBlocks) {}

    void createEdge(size_t a, size_t b) {
        children[a].insert(b);
        parents[b].insert(a);
    }

    BitSet liveBlocks() {
        BitSet liveBlocks(numBlocks);
        vector<int> blocksToIter = vector<int>(roots.begin(), roots.end());
        int currentBlock;
        while(blocksToIter.size() != 0) {
            currentBlock = blocksToIter.back();
            blocksToIter.pop_back();
            if(!liveBlocks.contains(currentBlock)) {
                liveBlocks.add(currentBlock);
                for(int child : children[currentBlock]) {
                    blocksToIter.push_back(child);
                }
            }
        }
        return liveBlocks;
    }
};

Dominance computeDominance(CFG* cfg, bool forward) {
    size_t numBlocks = cfg->blocks.size();
    if(numBlocks == 0) {
        throw invalid_argument("cfg->blocks cannot have size 0");
    }
    
    // Build flow graph
    FlowGraph flowGraph(numBlocks);
    if(forward) {
        flowGraph.roots.insert(0);
    } else {
        for(size_t b = 0; b < numBlocks; b++) {
            CFGTerminator& term = cfg->blocks[b].terminator;
            if(term.type == CFGTerminatorType::Return) {
                flowGraph.roots.insert(b);
            }
        }
    }
    for(size_t b = 0; b < numBlocks; b++) {
        CFGBlock& block = cfg->blocks[b];
        for(int child : (forward ? block.succs : block.preds)) {
            flowGraph.createEdge(b, child);
        }
    }

    // Search for orphans
    BitSet liveBlocks = flowGraph.liveBlocks();
    vector<set<int>> liveParents(numBlocks);
    for(size_t b = 0; b < numBlocks; b++) {
        for(int parent : flowGraph.parents[b]) {
            if(liveBlocks.contains(parent)) {
                liveParents[b].insert(parent);
            }
        }
    }

    // Create dominance object
    Dominance dominance(numBlocks);

    // initialize dom
    for(size_t b = 0; b < numBlocks; b++) {
        if(flowGraph.roots.contains(b)) {
            dominance.dom[b].add(b);
        } else {
            dominance.dom[b].setAll();
        }
    }

    bool change = true;
    while(change) {
        change = 0;
        for(size_t b = 0; b < numBlocks; b++) {
            if(!flowGraph.roots.contains(b)) {
                BitSet dom(numBlocks);
                if(!liveParents[b].empty()) {
                    dom.setAll();
                } 
                for(int parent : liveParents[b]) {
                    dom.intersect(dominance.dom[parent]);
                }
                dom.add(b);
                if(dominance.dom[b] != dom) {
                    dominance.dom[b] = dom;
                    change = true;
                }
            }
        }
    }

    for(size_t b = 0; b < numBlocks; b++) {
        BitSet strictDom = dominance.dom[b];
        strictDom.remove(b);
        for (size_t d = 0; d < numBlocks; d++)
        {
            if(strictDom.contains(d)) {
                // d dominates b
                if(dominance.dom[d] == strictDom) {
                    dominance.iDom[b] = d;
                    break;
                }
            }
        }
    }

    // compute dominance frontiers
    for(size_t b = 0; b < numBlocks; b++) {
        for(size_t n = 0; n < numBlocks; n++) {
            // n is in the dominance frontier of b if
            //     b does not strictly dominate n
            //     b dominates at least 1 pred of n
            if(!dominance.dom[n].contains(b) || n == b) {
                bool dominatesPred = false;
                for(int parent : liveParents[n]) {
                    if(dominance.dom[parent].contains(b)) {
                        dominatesPred = true;
                        break;
                    }
                }
                if(dominatesPred) {
                    dominance.domF[b].add(n);
                }
            }
        }
    }

    return dominance;
}

DominatorTree::DominatorTree(const Dominance& dominance) {
    children = vector<vector<int>>(dominance.numBlocks);
    for(size_t b = 1; b < dominance.numBlocks; b++) {
        int iDom = dominance.iDom[b];
        if(iDom >= (int)dominance.numBlocks) {
            throw logic_error("Invalid idom");
        }
        if(iDom >= 0) {
            children[dominance.iDom[b]].push_back(b);
        }
    }
}

DominatorTree::DominatorTree(CFG* cfg, bool forward) : DominatorTree(computeDominance(cfg, forward)) {}
