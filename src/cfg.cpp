#include "cfg.hpp"

#include <algorithm>
#include <optional>
#include <utility>

namespace ce {
namespace {

// An edge whose source is known but whose target is not yet. Building works by
// carrying a list of loose ends from one statement to the next: each new node
// ties up the ends so far and leaves its own.
struct LooseEnd {
    int from = 0;
    std::string label;
};
using LooseEnds = std::vector<LooseEnd>;

// Builds the graph of one function, or of the code outside functions.
class GraphBuilder {
public:
    GraphBuilder(FlowChart& chart, std::string name) : chart_(chart) {
        index_ = static_cast<int>(chart.graphs.size());
        chart.graphs.emplace_back();  // keeps our place while inner functions are built
        graph_.name = std::move(name);
        add(NodeKind::Start, "Start", {});
        add(NodeKind::End, "End", {});
    }

    void build(const std::vector<Stmt>& body) {
        connect(block(body, {{Graph::kStart, ""}}), Graph::kEnd);
        chart_.graphs[index_] = std::move(graph_);
    }

private:
    int add(NodeKind kind, std::string text, LineSpan span, std::vector<std::string> calls = {}) {
        Node node{kind, std::move(text), {}, std::move(calls)};
        for (int line = span.first; line > 0 && line <= span.last; ++line) {
            node.lines.push_back(line);
        }
        graph_.nodes.push_back(std::move(node));
        graph_.edges.emplace_back();
        const int id = static_cast<int>(graph_.nodes.size()) - 1;
        if (span.first > 0) recordLine(span, id);
        return id;
    }

    // Several statements can share a line, as in `if x: return`. The first one
    // owns the line, so a line never has two answers.
    void recordLine(LineSpan span, int node) {
        const NodeRef ref{index_, node};
        if (chart_.nodeOfLine.emplace(span.first, ref).second) {
            chart_.lines.push_back({span.first, span.last, ref});
        }
        for (int line = span.first + 1; line <= span.last; ++line) {
            chart_.nodeOfLine.emplace(line, ref);
        }
    }

    void connect(const LooseEnds& ends, int to) {
        for (const LooseEnd& end : ends) graph_.edges[end.from].push_back({to, end.label});
    }

    // Adds a node after `in` and returns its id.
    int addAfter(const LooseEnds& in, NodeKind kind, const std::string& text, LineSpan span,
                 const ExprFacts& facts) {
        const int id = add(kind, text, span, facts.calls);
        connect(in, id);
        return id;
    }

    LooseEnds block(const std::vector<Stmt>& body, LooseEnds in) {
        for (const Stmt& s : body) in = statement(s, in);
        return in;
    }

    // Draws one statement after `in`. Returns the ends that lead to whatever
    // comes next, which is none after a jump such as `return`.
    LooseEnds statement(const Stmt& s, const LooseEnds& in) {
        switch (s.kind) {
            case StmtKind::Docstring: return in;
            case StmtKind::If: return ifStatement(s, in);
            case StmtKind::While:
            case StmtKind::For: return loop(s, in);
            default: return {{addAfter(in, simpleKind(s), s.text, s.header, s.facts), ""}};
        }
    }

    static NodeKind simpleKind(const Stmt& s) {
        return s.facts.calls.empty() ? NodeKind::Statement : NodeKind::Call;
    }

    LooseEnds ifStatement(const Stmt& s, LooseEnds in) {
        LooseEnds out;
        auto append = [&out](const LooseEnds& ends) {
            out.insert(out.end(), ends.begin(), ends.end());
        };
        int test = 0;
        for (const Clause& c : s.clauses) {
            test = addAfter(in, NodeKind::Condition, c.text, c.header, c.facts);
            append(block(c.body, branch(test, "True", c.facts.constant != false)));
            in = branch(test, "False", c.facts.constant != true);
        }
        if (s.elseLine > 0) chart_.nodeOfLine.emplace(s.elseLine, NodeRef{index_, test});
        append(block(s.orelse, in));
        if (out.size() < 2) return out;  // only one way on, so nothing to merge

        const int merge = add(NodeKind::Merge, "", {});
        connect(out, merge);
        return {{merge, ""}};
    }

    // A header node, a back edge from the end of the body, and an exit edge.
    LooseEnds loop(const Stmt& s, const LooseEnds& in) {
        const bool isFor = s.kind == StmtKind::For;
        const int header = addAfter(in, NodeKind::Loop, s.text, s.header, s.facts);
        const std::optional<bool> constant = s.facts.constant;

        connect(block(s.clauses[0].body, branch(header, isFor ? "next" : "True", constant != false)),
                header);

        LooseEnds out = branch(header, isFor ? "done" : "False", constant != true);
        if (s.elseLine > 0) {
            chart_.nodeOfLine.emplace(s.elseLine, NodeRef{index_, header});
            out = block(s.orelse, out);
        }
        return out;
    }

    // One side of a test. A side that can never be taken, as with `if False:`,
    // gets no edge, so the search later reports the code there as unreachable.
    static LooseEnds branch(int test, const char* label, bool possible) {
        if (!possible) return {};
        return {{test, label}};
    }

    FlowChart& chart_;
    int index_ = 0;
    Graph graph_;
};

} // namespace

FlowChart buildFlowChart(const Program& program) {
    FlowChart chart;
    GraphBuilder(chart, "Main program").build(program.body);
    std::ranges::sort(chart.lines, {}, &CodeLine::line);
    return chart;
}

} // namespace ce
