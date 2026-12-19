// Control-flow graph tests. Nodes are named by their line number, so the
// expected edges can be checked by reading the code next to them.
#include "helpers.hpp"

#include <doctest/doctest.h>

using ce::NodeKind;
using Edges = std::vector<std::string>;

TEST_CASE("graph: statements run in order") {
    const auto chart = chartOf("a = 1\nb = 2\n");
    REQUIRE(chart.graphs.size() == 1);
    CHECK(edgesOf(chart.graphs[0]) == Edges{"1 -> 2", "2 -> End", "Start -> 1"});
}

TEST_CASE("graph 1: if/else has one condition, two branches and one merge") {
    const auto chart = chartOf(sample("01_if_else.py"));
    const ce::Graph& g = chart.graphs[0];
    CHECK(countKind(g, NodeKind::Condition) == 1);
    CHECK(countKind(g, NodeKind::Merge) == 1);
    CHECK(edgesOf(g) == Edges{"1 -> 2", "2 -False-> 5", "2 -True-> 3", "3 -> Merge", "5 -> Merge",
                              "6 -> End", "Merge -> 6", "Start -> 1"});
}

TEST_CASE("graph: if without else goes from the condition to the merge") {
    const auto chart = chartOf("if a:\n    b = 1\nc = 2\n");
    CHECK(edgesOf(chart.graphs[0]) == Edges{"1 -False-> Merge", "1 -True-> 2", "2 -> Merge",
                                            "3 -> End", "Merge -> 3", "Start -> 1"});
}

TEST_CASE("graph: each elif is tested only when the one before it is false") {
    const auto chart = chartOf("if a:\n    x = 1\nelif b:\n    x = 2\nelif c:\n    x = 3\nelse:\n    x = 4\n");
    const ce::Graph& g = chart.graphs[0];
    CHECK(countKind(g, NodeKind::Condition) == 3);
    CHECK(countKind(g, NodeKind::Merge) == 1);
    CHECK(hasEdge(g, "1 -False-> 3"));
    CHECK(hasEdge(g, "3 -False-> 5"));
    CHECK(hasEdge(g, "5 -False-> 8"));
}

TEST_CASE("graph: a test that is always false has no True edge") {
    const auto chart = chartOf("if False:\n    a = 1\nb = 2\n");
    CHECK_FALSE(hasEdge(chart.graphs[0], "1 -True-> 2"));
}

TEST_CASE("lines: a line shared by two statements belongs to the first one") {
    const auto chart = chartOf("x = 1; y = 2\nif x: y = 3\n");
    REQUIRE(chart.lines.size() == 2);
    const ce::Graph& g = chart.graphs[0];
    CHECK(g.nodes[chart.nodeOfLine.at(1).node].text == "x = 1");
    CHECK(g.nodes[chart.nodeOfLine.at(2).node].kind == NodeKind::Condition);
}

TEST_CASE("lines: comments, blank lines and docstrings have no node") {
    const auto chart = chartOf("\"\"\"About\nthis\"\"\"\n# note\n\nx = 1\n");
    CHECK(chart.lines.size() == 1);
    CHECK(chart.nodeOfLine.size() == 1);
    CHECK(chart.nodeOfLine.contains(5));
}
