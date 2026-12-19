// The control-flow graph: what can run after what.
//
// Each function gets its own directed graph, and so does the code outside
// functions. A graph is stored as an ADJACENCY LIST: edges[i] holds the edges
// that leave node i. Most nodes have one or two edges, so this takes space
// proportional to the code, where a matrix would take the square of it.
#pragma once

#include "ast.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace ce {

enum class NodeKind {
    Start,
    End,
    Statement,
    Call,        // a statement that calls a function
    Condition,
    Loop,
    Return,
    Break,
    Continue,
    Raise,
    Define,      // a `def` or `class` line as seen by the code around it
    Merge,       // where the branches of an `if` meet again; has no code
    Unsupported, // a construct drawn as one box, with a warning
};

struct Node {
    NodeKind kind = NodeKind::Statement;
    std::string text;
    std::vector<int> lines;         // source lines, empty for Start, End and Merge
    std::vector<std::string> calls; // functions this node calls
};

struct Edge {
    int to = 0;
    std::string label;
};

struct Graph {
    static constexpr int kStart = 0;
    static constexpr int kEnd = 1;

    std::string name; // "Main program", "area" or "Shape.area"
    int firstLine = 0;
    int lastLine = 0;
    std::vector<Node> nodes;
    std::vector<std::vector<Edge>> edges; // edges[i] leave nodes[i]
};

struct NodeRef {
    int graph = 0;
    int node = 0;
    bool operator==(const NodeRef&) const = default;
};

// A line that does something when the program runs. `lastLine` is larger than
// `line` when one statement covers several lines.
struct CodeLine {
    int line = 0;
    int lastLine = 0;
    NodeRef node;
};

struct Warning {
    int line = 0;
    std::string message;
};

struct FlowChart {
    std::vector<Graph> graphs;
    std::vector<CodeLine> lines;              // in source order, one for each line
    std::unordered_map<int, NodeRef> nodeOfLine; // HASH MAP: any line of code -> its node
    std::vector<Warning> warnings;
};

// Visits every statement once, so the work grows in step with the code.
FlowChart buildFlowChart(const Program& program);

} // namespace ce
