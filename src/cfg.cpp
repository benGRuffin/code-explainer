#include "cfg.hpp"

#include <algorithm>
#include <format>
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
    // `header` is the line span of a function's `def`, or empty for the code
    // outside functions.
    GraphBuilder(FlowChart& chart, std::string name, const std::string& title, LineSpan header)
        : chart_(chart) {
        index_ = static_cast<int>(chart.graphs.size());
        chart.graphs.emplace_back();  // keeps our place while inner functions are built
        graph_.name = std::move(name);
        add(NodeKind::Start, title.empty() ? "Start" : "Start: " + title, header);
        add(NodeKind::End, "End", {});
    }

    // Draws the function `s` as a graph of its own. `prefix` is "Shape." for a
    // method of the class Shape.
    static void drawFunction(FlowChart& chart, const std::string& prefix, const Stmt& s) {
        if (s.isAsync) {
            warn(chart, s, std::format("'{}' is async. Its steps are drawn in order, but not the "
                                       "points where it waits.", s.name));
        }
        if (s.isGenerator) {
            warn(chart, s, std::format("'{}' uses yield. Its steps are drawn in order, but not the "
                                       "points where it pauses and resumes.", s.name));
        }
        GraphBuilder builder(chart, prefix + s.name, s.name + "(" + s.parameters + ")", s.header);
        builder.prefix_ = prefix + s.name + ".";
        builder.build(s.clauses[0].body);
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

    // An `else:` line has no node of its own, so it leads to the test it belongs
    // to. Call this after drawing the body: in `else: x = 1`, x = 1 owns the line.
    void linkElse(const Stmt& s, int test) {
        if (s.elseLine > 0) chart_.nodeOfLine.emplace(s.elseLine, NodeRef{index_, test});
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
            case StmtKind::With:
                return block(s.clauses[0].body,
                             {{addAfter(in, simpleKind(s), s.text, s.header, s.facts), ""}});
            case StmtKind::Break: {
                const int id = addAfter(in, NodeKind::Break, s.text, s.header, s.facts);
                loops_.back().breaks.push_back({id, ""});
                return {};
            }
            case StmtKind::Continue: {
                const int id = addAfter(in, NodeKind::Continue, s.text, s.header, s.facts);
                connect({{id, ""}}, loops_.back().header);
                return {};
            }
            case StmtKind::Return: {
                const int id = addAfter(in, NodeKind::Return, s.text, s.header, s.facts);
                connect({{id, ""}}, Graph::kEnd);
                return {};
            }
            case StmtKind::Raise: {
                const int id = addAfter(in, NodeKind::Raise, s.text, s.header, s.facts);
                connect({{id, "error"}}, Graph::kEnd);
                return {};
            }
            case StmtKind::FunctionDef: return define(s, in);
            case StmtKind::ClassDef: return classDef(s, in);
            case StmtKind::Try:
            case StmtKind::Match: return unsupported(s, in);
            case StmtKind::Simple: break;
        }
        return {{addAfter(in, simpleKind(s), s.text, s.header, s.facts), ""}};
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
        append(block(s.orelse, in));
        linkElse(s, test);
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

        loops_.push_back({header, {}});
        connect(block(s.clauses[0].body, branch(header, isFor ? "next" : "True", constant != false)),
                header);
        const LooseEnds breaks = std::move(loops_.back().breaks);
        loops_.pop_back();

        LooseEnds out = branch(header, isFor ? "done" : "False", constant != true);
        if (s.elseLine > 0) {  // runs when the loop finishes, but not after `break`
            out = block(s.orelse, out);
            linkElse(s, header);
        }
        out.insert(out.end(), breaks.begin(), breaks.end());
        return out;
    }

    // A `def` does not run the function. It only makes the name, so the code
    // around it gets one box, and the function gets a graph of its own.
    LooseEnds define(const Stmt& s, const LooseEnds& in) {
        drawFunction(chart_, prefix_, s);
        return {{addAfter(in, NodeKind::Define, "define " + s.name, s.header, s.facts), ""}};
    }

    // The code in a class body runs once, when the class is made, so it is drawn
    // with the code around it. Each method gets a graph of its own.
    LooseEnds classDef(const Stmt& s, const LooseEnds& in) {
        if (!s.bases.empty() && s.bases != "object") {
            warn(s, std::format("'{}' is built from another class ({}). What it inherits is not "
                                "shown.", s.name, s.bases));
        }
        LooseEnds out{{addAfter(in, NodeKind::Define, "define class " + s.name, s.header, s.facts), ""}};
        const std::string saved = std::exchange(prefix_, prefix_ + s.name + ".");
        for (const Stmt& inner : s.clauses[0].body) {
            if (inner.kind == StmtKind::FunctionDef) drawFunction(chart_, prefix_, inner);
            else out = statement(inner, out);
        }
        prefix_ = saved;
        return out;
    }

    // `try` and `match` become one box. The box may still leave by a `return`,
    // `break` or `continue` inside it. Those edges are added, so that code after
    // the box is never wrongly reported as unreachable.
    LooseEnds unsupported(const Stmt& s, const LooseEnds& in) {
        const bool isTry = s.kind == StmtKind::Try;
        Exits exits;
        findExits(s, true, exits);
        const std::string lines = std::format("lines {}-{}", s.header.first, s.lastLine);
        warn(s, std::format("{} is not supported yet, so {} are drawn as one box.",
                            isTry ? "try/except" : "match", lines));

        const int id = add(NodeKind::Unsupported, std::format("{} ({})", isTry ? "try" : s.text, lines),
                           {}, std::move(exits.calls));
        for (int line = s.header.first; line <= s.lastLine; ++line) {
            graph_.nodes[id].lines.push_back(line);
        }
        recordInside(s, id);
        for (int line = s.header.first; line <= s.lastLine; ++line) {
            chart_.nodeOfLine.emplace(line, NodeRef{index_, id});
        }
        connect(in, id);
        if (exits.byReturn) connect({{id, "may return"}}, Graph::kEnd);
        if (exits.byContinue) connect({{id, "may continue"}}, loops_.back().header);
        if (exits.byBreak) loops_.back().breaks.push_back({id, "may break"});
        return {{id, ""}};
    }

    struct Exits {
        bool byReturn = false;
        bool byBreak = false;
        bool byContinue = false;
        std::vector<std::string> calls;
    };

    // Looks inside a box for ways out of it. `ownLoop` is false inside a nested
    // loop, whose `break` and `continue` stay within the box.
    static void findExits(const Stmt& s, bool ownLoop, Exits& exits) {
        if (s.kind == StmtKind::FunctionDef || s.kind == StmtKind::ClassDef) return;
        if (s.kind == StmtKind::Return) exits.byReturn = true;
        if (s.kind == StmtKind::Break && ownLoop) exits.byBreak = true;
        if (s.kind == StmtKind::Continue && ownLoop) exits.byContinue = true;
        auto addCalls = [&exits](const ExprFacts& facts) {
            exits.calls.insert(exits.calls.end(), facts.calls.begin(), facts.calls.end());
        };
        if (s.clauses.empty() || s.kind == StmtKind::Match) addCalls(s.facts);
        const bool isLoop = s.kind == StmtKind::For || s.kind == StmtKind::While;
        for (const Clause& c : s.clauses) {
            addCalls(c.facts);
            for (const Stmt& inner : c.body) findExits(inner, ownLoop && !isLoop, exits);
        }
        for (const Stmt& inner : s.orelse) findExits(inner, ownLoop, exits);
    }

    // Every line of code inside a box still gets its own explanation, and the
    // box is its node.
    void recordInside(const Stmt& s, int node) {
        if (s.kind == StmtKind::Docstring) return;
        if (s.clauses.empty() || s.kind == StmtKind::Match) recordLine(s.header, node);
        for (const Clause& c : s.clauses) {
            if (c.executable) recordLine(c.header, node);
            for (const Stmt& inner : c.body) recordInside(inner, node);
        }
        for (const Stmt& inner : s.orelse) recordInside(inner, node);
    }

    void warn(const Stmt& s, std::string message) { warn(chart_, s, std::move(message)); }

    static void warn(FlowChart& chart, const Stmt& s, std::string message) {
        chart.warnings.push_back({s.header.first, std::move(message)});
    }

    // One side of a test. A side that can never be taken, as with `if False:`,
    // gets no edge, so the search later reports the code there as unreachable.
    static LooseEnds branch(int test, const char* label, bool possible) {
        if (!possible) return {};
        return {{test, label}};
    }

    struct OpenLoop {
        int header = 0;
        LooseEnds breaks;  // wait here until we know what follows the loop
    };

    FlowChart& chart_;
    int index_ = 0;
    Graph graph_;
    std::string prefix_;           // "Shape." while reading the methods of Shape
    std::vector<OpenLoop> loops_;  // STACK: the last entry is the innermost loop
};

// When a program is nothing but functions, the code outside them does nothing
// worth a diagram of its own.
bool onlyDefinesFunctions(const Program& program) {
    bool any = false;
    for (const Stmt& s : program.body) {
        if (s.kind != StmtKind::FunctionDef && s.kind != StmtKind::Docstring) return false;
        any = any || s.kind == StmtKind::FunctionDef;
    }
    return any;
}

} // namespace

FlowChart buildFlowChart(const Program& program) {
    FlowChart chart;
    if (onlyDefinesFunctions(program)) {
        for (const Stmt& s : program.body) {
            if (s.kind == StmtKind::FunctionDef) GraphBuilder::drawFunction(chart, "", s);
        }
    } else {
        GraphBuilder(chart, "Main program", "", {}).build(program.body);
    }
    std::ranges::sort(chart.lines, {}, &CodeLine::line);
    std::ranges::stable_sort(chart.warnings, {}, &Warning::line);
    return chart;
}

} // namespace ce
