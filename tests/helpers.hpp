// Small helpers that make graph tests read like the flowchart.
#pragma once

#include "cfg.hpp"
#include "parser.hpp"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

inline ce::FlowChart chartOf(const std::string& source) {
    return ce::buildFlowChart(ce::parseProgram(source));
}

inline std::string readFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path);
    return {std::istreambuf_iterator<char>(in), {}};
}

inline std::string sample(const std::string& name) {
    return readFile(std::string(PROJECT_DIR) + "/tests/samples/" + name);
}

inline int countKind(const ce::Graph& g, ce::NodeKind kind) {
    return static_cast<int>(std::ranges::count(g.nodes, kind, &ce::Node::kind));
}

// A short name for a node: its line number, or Start, End or Merge.
inline std::string nameOf(const ce::Graph& g, int node) {
    const ce::Node& n = g.nodes[node];
    if (n.kind == ce::NodeKind::Start) return "Start";
    if (n.kind == ce::NodeKind::End) return "End";
    if (n.kind == ce::NodeKind::Merge) return "Merge";
    return std::to_string(n.lines.front());
}

// Every edge as "2 -True-> 3" or "3 -> End", sorted.
inline std::vector<std::string> edgesOf(const ce::Graph& g) {
    std::vector<std::string> out;
    for (std::size_t from = 0; from < g.edges.size(); ++from) {
        for (const ce::Edge& e : g.edges[from]) {
            out.push_back(nameOf(g, static_cast<int>(from)) + " -" +
                          (e.label.empty() ? "" : e.label + "-") + "> " + nameOf(g, e.to));
        }
    }
    std::ranges::sort(out);
    return out;
}

inline bool hasEdge(const ce::Graph& g, const std::string& edge) {
    return std::ranges::count(edgesOf(g), edge) == 1;
}
