#include "analysis.hpp"
#include "helpers.hpp"

#include <doctest/doctest.h>

#include <random>

namespace {

ce::Analysis analysisOf(const std::string& source, int graph = 0) {
    return ce::analyze(chartOf(source).graphs.at(graph));
}

using Lines = std::vector<int>;

} // namespace

TEST_CASE("analysis: complexity is one more than the number of decisions") {
    CHECK(analysisOf("a = 1\n").complexity == 1);
    CHECK(analysisOf(sample("01_if_else.py")).complexity == 2);
    CHECK(analysisOf(sample("02_for_accumulator.py")).complexity == 2);
    CHECK(analysisOf(sample("03_nested_loops.py")).complexity == 6);  // 2 loops, 3 ifs
    CHECK(analysisOf("if a:\n    x\nelif b:\n    x\nelif c:\n    x\n").complexity == 4);
}

TEST_CASE("analysis: back edges are found, and each loop is counted once") {
    const auto a = analysisOf(sample("02_for_accumulator.py"));
    CHECK(a.backEdges.size() == 1);
    CHECK(a.loops == 1);
    // `continue` adds a second way back to the same header.
    const auto b = analysisOf("for x in xs:\n    if x:\n        continue\n    y = x\n");
    CHECK(b.backEdges.size() == 2);
    CHECK(b.loops == 1);
    CHECK(analysisOf(sample("03_nested_loops.py")).loops == 2);
    CHECK(analysisOf("if a:\n    b\nc\n").loops == 0);
}

TEST_CASE("analysis 9: code after return is unreachable and does not change the count") {
    const std::string source = sample("09_after_return.py");
    const auto a = analysisOf(source);
    CHECK(a.unreachableLines == Lines{3, 4, 5});
    CHECK(a.complexity == 1);  // the `if` on line 4 can never run
}

TEST_CASE("analysis: other ways to be unreachable") {
    CHECK(analysisOf("while True:\n    x = 1\ny = 2\n").unreachableLines == Lines{3});
    CHECK(analysisOf("if False:\n    x = 1\n").unreachableLines == Lines{2});
    CHECK(analysisOf("for x in xs:\n    break\n    y = 1\n").unreachableLines == Lines{3});
    CHECK(analysisOf("if a:\n    raise E\nelse:\n    raise F\nz = 1\n").unreachableLines == Lines{5});
    CHECK(analysisOf("while True:\n    if x:\n        break\ny = 2\n").unreachableLines.empty());
}

TEST_CASE("analysis: an endless loop has one path, not two") {
    CHECK(analysisOf("while True:\n    tick()\n").complexity == 1);
    CHECK(analysisOf("while True:\n    if x:\n        break\n").complexity == 2);
}

TEST_CASE("analysis: each function is counted on its own") {
    const std::string source =
        "def f(x):\n    if x:\n        return 1\n    return 2\n"
        "def g(x):\n    for i in x:\n        if i:\n            return i\n"
        "f(1)\ng([])\n";
    CHECK(analysisOf(source, 0).complexity == 1);
    CHECK(analysisOf(source, 1).complexity == 2);
    CHECK(analysisOf(source, 2).complexity == 3);
}

TEST_CASE("analysis: recursion is recognized by name") {
    CHECK(analysisOf("def f(n):\n    return f(n - 1)\n").recursive);
    CHECK_FALSE(analysisOf("def f(n):\n    return g(n - 1)\n").recursive);
    const std::string method =
        "class Tree:\n    def size(self):\n        return self.size() + len(self.items)\n";
    CHECK(analysisOf(method, 1).recursive);
    CHECK_FALSE(analysisOf("class A:\n    def add(self, x):\n        self.items.add(x)\n", 1).recursive);
}

TEST_CASE("analysis: a box for try/except marks the numbers as approximate") {
    const auto a = analysisOf(sample("07_try_except.py"));
    CHECK(a.approximate);
    CHECK(a.unreachableLines.empty());
}

// Two independent ways to count must agree on random programs: E - N + 2, and
// one plus the extra edges that leave each reachable decision.
TEST_CASE("analysis: E - N + 2 agrees with counting decisions on random programs") {
    std::mt19937 rng(277);
    auto pick = [&rng](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };

    auto write = [&](auto&& self, int depth, int indent, bool inLoop) -> std::string {
        const std::string pad(static_cast<std::size_t>(indent), ' ');
        std::string out;
        for (int i = 0, n = 1 + pick(3); i < n; ++i) {
            const int choice = depth == 0 ? pick(3) : pick(8);
            if (choice == 1 && inLoop) out += pad + (pick(2) ? "break\n" : "continue\n");
            else if (choice == 2 && pick(3) == 0) out += pad + "return x\n";
            else if (choice <= 3) out += pad + "x = step(x)\n";
            else if (choice == 4) out += pad + "for i in x:\n" + self(self, depth - 1, indent + 1, true);
            else if (choice == 5) out += pad + (pick(4) ? "while x:\n" : "while True:\n") + self(self, depth - 1, indent + 1, true);
            else {
                out += pad + "if x:\n" + self(self, depth - 1, indent + 1, inLoop);
                if (pick(2)) out += pad + "elif y:\n" + self(self, depth - 1, indent + 1, inLoop);
                if (pick(2)) out += pad + "else:\n" + self(self, depth - 1, indent + 1, inLoop);
            }
        }
        return out;
    };

    for (int round = 0; round < 500; ++round) {
        const std::string source = "def f(x, y):\n" + write(write, 4, 1, false);
        CAPTURE(source);
        const auto chart = chartOf(source);
        const ce::Graph& g = chart.graphs[0];
        const ce::Analysis a = ce::analyze(g);
        int decisions = 0;
        for (std::size_t i = 0; i < g.nodes.size(); ++i) {
            if (a.reachable[i] && i != ce::Graph::kEnd) {
                decisions += static_cast<int>(g.edges[i].size()) - 1;
            }
            if (a.reachable[i] && i != ce::Graph::kEnd) CHECK(!g.edges[i].empty());
        }
        CHECK(a.complexity == decisions + 1);
    }
}
