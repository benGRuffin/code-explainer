#include "api.hpp"

#include "analysis.hpp"
#include "cfg.hpp"
#include "mermaid.hpp"
#include "parser.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <format>

namespace ce {
namespace {

using nlohmann::json;

constexpr std::size_t kMaxBytes = 100'000;
constexpr int kMaxLines = 2000;

std::string write(const json& value) {
    return value.dump(-1, ' ', false, json::error_handler_t::replace);
}

void checkSize(const std::string& source) {
    if (source.size() > kMaxBytes || std::ranges::count(source, '\n') > kMaxLines) {
        throw SyntaxError(1, 1, std::format("this program is too long; the limit is {} lines",
                                            kMaxLines));
    }
}

json graphToJson(const Graph& g, int index) {
    const Analysis a = analyze(g);
    json nodes = json::array();
    for (int i = 0; i < static_cast<int>(g.nodes.size()); ++i) {
        nodes.push_back({{"id", nodeId({index, i})},
                         {"kind", kindName(g.nodes[i].kind)},
                         {"text", g.nodes[i].text},
                         {"lines", g.nodes[i].lines},
                         {"reachable", static_cast<bool>(a.reachable[i])}});
    }
    json edges = json::array();
    for (int from = 0; from < static_cast<int>(g.edges.size()); ++from) {
        for (int i = 0; i < static_cast<int>(g.edges[from].size()); ++i) {
            edges.push_back({{"from", nodeId({index, from})},
                             {"to", nodeId({index, g.edges[from][i].to})},
                             {"label", g.edges[from][i].label},
                             {"back", a.backEdges.contains({from, i})}});
        }
    }
    return {{"name", g.name},
            {"nodes", nodes},
            {"edges", edges},
            {"mermaid", toMermaid(g, a, index)},
            {"complexity", a.complexity},
            {"approximate", a.approximate},
            {"loops", a.loops},
            {"recursive", a.recursive},
            {"unreachableLines", a.unreachableLines}};
}

} // namespace

std::string analyzeToJson(const std::string& source) {
    try {
        checkSize(source);
        const FlowChart chart = buildFlowChart(parseProgram(source));
        json graphs = json::array();
        for (int i = 0; i < static_cast<int>(chart.graphs.size()); ++i) {
            graphs.push_back(graphToJson(chart.graphs[i], i));
        }
        json lines = json::array();
        for (const CodeLine& l : chart.lines) {
            lines.push_back({{"line", l.line},
                             {"lastLine", l.lastLine},
                             {"node", nodeId(l.node)},
                             {"kind", kindName(chart.graphs[l.node.graph].nodes[l.node.node].kind)}});
        }
        json nodeOfLine = json::object();
        for (const auto& [line, ref] : chart.nodeOfLine) {
            nodeOfLine[std::to_string(line)] = nodeId(ref);
        }
        json warnings = json::array();
        for (const Warning& w : chart.warnings) {
            warnings.push_back({{"line", w.line}, {"message", w.message}});
        }
        return write({{"ok", true},
                      {"empty", chart.lines.empty()},
                      {"graphs", graphs},
                      {"lines", lines},
                      {"nodeOfLine", nodeOfLine},
                      {"warnings", warnings}});
    } catch (const SyntaxError& e) {
        return write({{"ok", false},
                      {"error", {{"line", e.line()}, {"column", e.column()}, {"message", e.what()}}}});
    }
}

std::string explanationsToJson(const Explanations& e) {
    if (!e.ok) return write({{"ok", false}, {"problem", e.problem}, {"message", e.message}});
    json lines = json::object();
    for (const auto& [line, text] : e.lines) lines[std::to_string(line)] = text;
    return write({{"ok", true},
                  {"source", e.source},
                  {"summary", e.summary},
                  {"lines", lines},
                  {"missing", e.missing}});
}

bool isValidCode(const std::string& source) {
    try {
        checkSize(source);
        parseProgram(source);
        return true;
    } catch (const SyntaxError&) {
        return false;
    }
}

} // namespace ce
