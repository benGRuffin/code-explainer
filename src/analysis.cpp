#include "analysis.hpp"

#include <algorithm>

namespace ce {
namespace {

// How the search sees a node. A gray node is on the current path, so an edge to
// a gray node closes a circle: that is a back edge, which means a loop.
enum class Color { White, Gray, Black };

struct Visit {
    int node = 0;
    std::size_t nextEdge = 0;
};

// Does the function call itself? A method does so through self or its class.
bool callsItself(const Graph& g) {
    const std::size_t dot = g.name.rfind('.');
    const bool inner = dot != std::string::npos;
    const std::string own = inner ? g.name.substr(dot + 1) : g.name;
    return std::ranges::any_of(g.nodes, [&](const Node& n) {
        return std::ranges::any_of(n.calls, [&](const std::string& call) {
            return call == own || (inner && (call == "self." + own || call == "cls." + own ||
                                             call == g.name));
        });
    });
}

} // namespace

Analysis analyze(const Graph& g) {
    Analysis result;
    std::vector<Color> color(g.nodes.size(), Color::White);
    std::set<int> loopHeaders;

    // Depth-first search with its own stack, so a long program cannot overflow
    // the call stack.
    std::vector<Visit> stack{{Graph::kStart}};
    color[Graph::kStart] = Color::Gray;
    while (!stack.empty()) {
        Visit& top = stack.back();
        const std::vector<Edge>& out = g.edges[top.node];
        if (top.nextEdge == out.size()) {
            color[top.node] = Color::Black;
            stack.pop_back();
            continue;
        }
        const int edge = static_cast<int>(top.nextEdge++);
        const int to = out[edge].to;
        if (color[to] == Color::Gray) {
            result.backEdges.emplace(top.node, edge);
            loopHeaders.insert(to);
        } else if (color[to] == Color::White) {
            color[to] = Color::Gray;
            stack.push_back({to});  // `top` is no longer valid after this line
        }
    }

    // Cyclomatic complexity counts only what can run. The End node always
    // counts, even when an endless loop means it is never reached, because the
    // formula assumes every graph has exactly one exit.
    int nodes = 0;
    int edges = 0;
    for (std::size_t i = 0; i < g.nodes.size(); ++i) {
        const bool seen = color[i] == Color::Black;
        result.reachable.push_back(seen);
        if (seen) edges += static_cast<int>(g.edges[i].size());
        if (seen || i == Graph::kEnd) ++nodes;
        if (!seen && !g.nodes[i].lines.empty()) {
            result.unreachableLines.push_back(g.nodes[i].lines.front());
        }
        if (g.nodes[i].kind == NodeKind::Unsupported) result.approximate = true;
    }
    result.complexity = edges - nodes + 2;
    result.loops = static_cast<int>(loopHeaders.size());
    result.recursive = callsItself(g);
    std::ranges::sort(result.unreachableLines);
    const auto repeated = std::ranges::unique(result.unreachableLines);
    result.unreachableLines.erase(repeated.begin(), repeated.end());
    return result;
}

} // namespace ce
