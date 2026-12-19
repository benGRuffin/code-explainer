#include "mermaid.hpp"

#include "text.hpp"

#include <format>
#include <utility>

namespace ce {
namespace {

constexpr std::size_t kMaxLabel = 70;

// The brackets that give each kind of node its shape.
std::pair<std::string_view, std::string_view> shapeOf(NodeKind kind) {
    switch (kind) {
        case NodeKind::Start:
        case NodeKind::End: return {"([", "])"};
        case NodeKind::Condition: return {"{", "}"};
        case NodeKind::Loop: return {"{{", "}}"};
        case NodeKind::Call:
        case NodeKind::Define: return {"[[", "]]"};
        case NodeKind::Return:
        case NodeKind::Raise: return {"[/", "/]"};
        case NodeKind::Merge: return {"((", "))"};
        default: return {"[", "]"};
    }
}

} // namespace

std::string nodeId(NodeRef ref) { return std::format("g{}n{}", ref.graph, ref.node); }

// Code is full of characters that mean something to Mermaid or to HTML. Letters,
// digits and spaces are kept, and every other ASCII character becomes a number
// code such as #34; for a quote mark. That leaves nothing to interpret.
std::string escapeLabel(std::string_view text) {
    std::string out;
    for (const char c : clip(text, kMaxLabel)) {
        const auto code = static_cast<unsigned char>(c);
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == ' ' || code >= 0x80;
        if (plain) out += c;
        else if (code < 0x20 || code == 0x7F) out += ' ';
        else out += std::format("#{};", static_cast<int>(code));
    }
    return out;
}

std::string_view kindName(NodeKind kind) {
    switch (kind) {
        case NodeKind::Start: return "start";
        case NodeKind::End: return "end";
        case NodeKind::Statement: return "statement";
        case NodeKind::Call: return "call";
        case NodeKind::Condition: return "condition";
        case NodeKind::Loop: return "loop";
        case NodeKind::Return: return "return";
        case NodeKind::Break: return "break";
        case NodeKind::Continue: return "continue";
        case NodeKind::Raise: return "raise";
        case NodeKind::Define: return "define";
        case NodeKind::Merge: return "merge";
        case NodeKind::Unsupported: return "unsupported";
    }
    return "statement";
}

std::string toMermaid(const Graph& g, const Analysis& analysis, int graphIndex) {
    auto id = [graphIndex](int node) { return nodeId({graphIndex, node}); };
    std::string out = "flowchart TD\n";

    for (int i = 0; i < static_cast<int>(g.nodes.size()); ++i) {
        const Node& n = g.nodes[i];
        const auto [open, close] = shapeOf(n.kind);
        const std::string label = n.kind == NodeKind::Merge ? " " : escapeLabel(n.text);
        out += std::format("  {}{}\"{}\"{}\n", id(i), open, label, close);
        // The "k-" keeps class names such as "end" away from Mermaid's own words.
        out += std::format("  class {} k-{}\n", id(i), kindName(n.kind));
        if (!analysis.reachable[i]) out += std::format("  class {} unreachable\n", id(i));
    }

    for (int from = 0; from < static_cast<int>(g.edges.size()); ++from) {
        for (int i = 0; i < static_cast<int>(g.edges[from].size()); ++i) {
            const Edge& e = g.edges[from][i];
            const bool back = analysis.backEdges.contains({from, i});
            const std::string label = e.label.empty() && back ? "repeat" : e.label;
            out += std::format("  {} {}{} {}\n", id(from), back ? "-.->" : "-->",
                               label.empty() ? "" : "|" + label + "|", id(e.to));
        }
    }
    return out;
}

} // namespace ce
