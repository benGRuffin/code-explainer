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

TEST_CASE("graph 2: a for loop has a back edge to its header and an exit edge") {
    const auto chart = chartOf(sample("02_for_accumulator.py"));
    const ce::Graph& g = chart.graphs[0];
    CHECK(countKind(g, NodeKind::Loop) == 1);
    CHECK(edgesOf(g) == Edges{"1 -> 2", "2 -done-> 4", "2 -next-> 3", "3 -> 2", "4 -> End",
                              "Start -> 1"});
}

TEST_CASE("graph: a while loop leaves when its test is false") {
    const auto chart = chartOf("n = 3\nwhile n > 0:\n    n -= 1\nprint(n)\n");
    CHECK(edgesOf(chart.graphs[0]) == Edges{"1 -> 2", "2 -False-> 4", "2 -True-> 3", "3 -> 2",
                                            "4 -> End", "Start -> 1"});
}

TEST_CASE("graph: both branches of an if inside a loop lead back to the header") {
    const auto chart = chartOf("for x in xs:\n    if x:\n        a = 1\n    else:\n        a = 2\n");
    const ce::Graph& g = chart.graphs[0];
    CHECK(hasEdge(g, "3 -> Merge"));
    CHECK(hasEdge(g, "5 -> Merge"));
    CHECK(hasEdge(g, "Merge -> 1"));
    CHECK(hasEdge(g, "1 -done-> End"));
}

TEST_CASE("graph: `while True` has no False edge") {
    const auto chart = chartOf("while True:\n    tick()\nafter = 1\n");
    const ce::Graph& g = chart.graphs[0];
    CHECK_FALSE(hasEdge(g, "1 -False-> 3"));
    CHECK(hasEdge(g, "2 -> 1"));
}

TEST_CASE("graph 3: break and continue go to the right loop") {
    const auto chart = chartOf(sample("03_nested_loops.py"));
    const ce::Graph& g = chart.graphs[0];
    // continue on line 4 goes to the inner header (line 2), not the outer (line 1).
    CHECK(hasEdge(g, "4 -> 2"));
    CHECK_FALSE(hasEdge(g, "4 -> 1"));
    // break on line 6 leaves the inner loop, so it goes to line 8.
    CHECK(hasEdge(g, "6 -> 8"));
    CHECK(hasEdge(g, "2 -done-> 8"));
    // break on line 9 leaves the outer loop.
    CHECK(hasEdge(g, "9 -> 10"));
    CHECK(hasEdge(g, "1 -done-> 10"));
    CHECK(hasEdge(g, "7 -> 2"));
}

TEST_CASE("graph: loop else runs after a finished loop, and break skips it") {
    const auto chart = chartOf(
        "for x in xs:\n    if x:\n        break\nelse:\n    none = 1\nafter = 2\n");
    const ce::Graph& g = chart.graphs[0];
    CHECK(hasEdge(g, "1 -done-> 5"));
    CHECK(hasEdge(g, "3 -> 6"));
    CHECK(hasEdge(g, "5 -> 6"));
}

TEST_CASE("graph: return and raise go to the end, and nothing follows them") {
    const auto chart = chartOf("def f(x):\n    if x:\n        return 1\n    raise ValueError(x)\n    y = 2\n");
    REQUIRE(chart.graphs.size() == 1);
    const ce::Graph& g = chart.graphs[0];
    CHECK(edgesOf(g) == Edges{"2 -False-> 4", "2 -True-> 3", "3 -> End", "4 -error-> End",
                              "5 -> End", "Start -> 2"});
}

TEST_CASE("graph: an if whose branches all return has no merge") {
    const auto chart = chartOf("def f(x):\n    if x:\n        return 1\n    else:\n        return 2\n");
    CHECK(countKind(chart.graphs[0], NodeKind::Merge) == 0);
}

TEST_CASE("functions: each gets its own graph, and the def line belongs to it") {
    const auto chart = chartOf("def f(a, b=1):\n    return a\n\nprint(f(2))\n");
    REQUIRE(chart.graphs.size() == 2);
    CHECK(chart.graphs[0].name == "Main program");
    CHECK(chart.graphs[1].name == "f");
    CHECK(chart.graphs[1].nodes[0].text == "Start: f(a, b=1)");
    CHECK(edgesOf(chart.graphs[0]) == Edges{"1 -> 4", "4 -> End", "Start -> 1"});
    CHECK(chart.nodeOfLine.at(1) == ce::NodeRef{1, ce::Graph::kStart});
    CHECK(chart.nodeOfLine.at(2).graph == 1);
    CHECK(chart.nodeOfLine.at(4).graph == 0);
}

TEST_CASE("functions: nested functions and methods have full names") {
    const auto chart = chartOf(
        "class Dog:\n    legs = 4\n    def bark(self):\n        def loud():\n            return 1\n        return loud()\n");
    REQUIRE(chart.graphs.size() == 3);
    CHECK(chart.graphs[1].name == "Dog.bark");
    CHECK(chart.graphs[2].name == "Dog.bark.loud");
    CHECK(edgesOf(chart.graphs[0]) == Edges{"1 -> 2", "2 -> End", "Start -> 1"});
    CHECK(chart.warnings.empty());
}

TEST_CASE("unsupported 7: try/except becomes one box with a warning") {
    const auto chart = chartOf(sample("07_try_except.py"));
    const ce::Graph& g = chart.graphs[0];
    REQUIRE(chart.warnings.size() == 1);
    CHECK(chart.warnings[0].line == 3);
    CHECK(chart.warnings[0].message.contains("lines 3-7 are drawn as one box"));
    CHECK(countKind(g, NodeKind::Unsupported) == 1);
    // The loop's only way out is the break inside the box. If the box hid it,
    // line 8 would look as if it could never run.
    CHECK(hasEdge(g, "3 -may break-> 8"));
    CHECK(hasEdge(g, "3 -> 2"));
    // Lines in the box are still lines of code, and they belong to the box.
    for (int line : {4, 5, 6, 7}) CHECK(chart.nodeOfLine.at(line) == chart.nodeOfLine.at(3));
}

TEST_CASE("unsupported: each unsupported feature warns and still draws something") {
    struct Case {
        const char* source;
        const char* warning;
    };
    const Case cases[] = {
        {"match x:\n    case 1:\n        y = 1\n    case _:\n        y = 2\nz = 3\n", "match is not supported"},
        {"class Cat(Animal):\n    def meow(self):\n        return 1\n", "built from another class (Animal)"},
        {"def count():\n    yield 1\n", "uses yield"},
        {"async def get():\n    await load()\n", "is async"},
    };
    for (const Case& c : cases) {
        CAPTURE(c.source);
        const auto chart = chartOf(c.source);
        REQUIRE(chart.warnings.size() == 1);
        CHECK(chart.warnings[0].message.contains(c.warning));
        CHECK(chart.graphs[0].nodes.size() > 2);
    }
}

TEST_CASE("unsupported: a break that belongs to a loop inside the box stays inside") {
    const auto chart = chartOf(
        "while go:\n    try:\n        for x in xs:\n            break\n    except E:\n        pass\n");
    CHECK_FALSE(hasEdge(chart.graphs[0], "2 -may break-> End"));
}

TEST_CASE("lines: every line of code has exactly one node, in every sample") {
    for (const char* name : {"01_if_else.py", "02_for_accumulator.py", "03_nested_loops.py",
                             "07_try_except.py"}) {
        CAPTURE(name);
        const auto chart = chartOf(sample(name));
        for (std::size_t i = 0; i < chart.lines.size(); ++i) {
            const ce::CodeLine& l = chart.lines[i];
            if (i > 0) CHECK(chart.lines[i - 1].line < l.line);
            CHECK(chart.nodeOfLine.at(l.line) == l.node);
            const auto& owned = chart.graphs[l.node.graph].nodes[l.node.node].lines;
            CHECK(std::ranges::count(owned, l.line) == 1);
        }
    }
}

TEST_CASE("regression 8: a statement on the same line as 'else:' owns that line") {
    const auto chart = chartOf("if a: b = 1\nelse: c = 2\nwhile a: a = 0\nelse: d = 3\n");
    std::vector<int> lines;
    for (const ce::CodeLine& l : chart.lines) lines.push_back(l.line);
    CHECK(lines == std::vector<int>{1, 2, 3, 4});
    const auto textOf = [&](int line) {
        const ce::NodeRef ref = chart.nodeOfLine.at(line);
        return chart.graphs[ref.graph].nodes[ref.node].text;
    };
    CHECK(textOf(2) == "c = 2");
    CHECK(textOf(4) == "d = 3");
}
