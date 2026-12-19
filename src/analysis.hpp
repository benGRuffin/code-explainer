// Facts worked out from a control-flow graph by one depth-first search.
#pragma once

#include "cfg.hpp"

#include <set>
#include <string>
#include <utility>
#include <vector>

namespace ce {

struct Analysis {
    std::vector<bool> reachable;              // one for each node
    std::set<std::pair<int, int>> backEdges;  // (from, index in edges[from])
    int loops = 0;                            // nodes that a back edge returns to
    int complexity = 1;                       // cyclomatic complexity, E - N + 2
    std::vector<int> unreachableLines;        // first line of each unreachable node
    bool approximate = false;                 // true when part was drawn as one box
    bool recursive = false;                   // the function calls itself by name
};

// O(N + E) time: the search enters each node once and follows each edge once.
// O(N) space: a color for each node, and a stack no longer than the graph.
Analysis analyze(const Graph& graph);

} // namespace ce
