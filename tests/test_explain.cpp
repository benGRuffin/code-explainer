// The explanations: the fixed rules, and the ones written for the examples.
#include "examples.hpp"
#include "explain.hpp"
#include "helpers.hpp"

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>

namespace {

std::map<int, ce::Explanation> explain(const std::string& source) {
    return ce::explainLines(ce::parseProgram(source));
}

// The beginner wording of line 1.
std::string plain(const std::string& source) { return explain(source).at(1).beginner; }

} // namespace

TEST_CASE("explain: every line of code has both wordings, in every sample") {
    for (const char* name : {"01_if_else.py", "02_for_accumulator.py", "03_nested_loops.py",
                             "05_ten_levels.py", "07_try_except.py", "09_after_return.py",
                             "10_fifty_lines.py", "programs/bank_account.py",
                             "programs/merge_sort.py", "programs/shopping.py"}) {
        CAPTURE(name);
        const std::string source = sample(name);
        const auto explanations = explain(source);
        for (const ce::CodeLine& line : chartOf(source).lines) {
            CAPTURE(line.line);
            REQUIRE(explanations.contains(line.line));
            CHECK_FALSE(explanations.at(line.line).beginner.empty());
            CHECK_FALSE(explanations.at(line.line).technical.empty());
        }
    }
}

TEST_CASE("explain: values that are stored") {
    CHECK(plain("total = 0") == "Sets `total` to `0`.");
    CHECK(plain("total = total + 1") == "Works out `total + 1` and stores the result back in `total`.");
    CHECK(plain("names = []") == "Makes an empty list called `names`.");
    CHECK(plain("scores = [91, 78, f(1, 2)]") == "Makes a list with 3 items and calls it `scores`.");
    CHECK(plain("a, b = b, a") == "Works out `b, a` and puts the parts into `a, b`, in that order.");
    CHECK(plain("count -= 2") == "Takes `2` away from `count`.");
    CHECK(plain("age = int(input())") ==
          "Waits for the user to type something, turns it into a whole number, and stores it in `age`.");
}

TEST_CASE("explain: a name inside another word or call is not the same variable") {
    CHECK(plain("x = item.x") == "Works out `item.x` and stores the result in `x`.");
    CHECK(plain("x = f(x=1)") == "Works out `f(x=1)` and stores the result in `x`.");
    CHECK(plain("f = lambda x=1: x") == "Makes a small function and calls it `f`.");
}

TEST_CASE("explain: a comparison becomes a question") {
    CHECK(plain("if a >= 90:\n    b = 1\n") ==
          "Asks a yes-or-no question: is `a` at least `90`? If yes, the indented lines below run. "
          "If no, they are skipped.");
    CHECK(plain("if a not in b: c = 1\n").contains("is `a` missing from `b`?"));
    CHECK(plain("if f(a == b): c = 1\n").contains("is `f(a == b)` true?"));
    CHECK(plain("if a < b and c: d = 1\n").contains("is `a < b and c` true?"));
    CHECK(plain("if 0 < a < 9: d = 1\n").contains("is `0 < a < 9` true?"));
}

TEST_CASE("explain: a test says where the program goes when the answer is no") {
    const auto lines = explain("if a:\n    b = 1\nelif c:\n    b = 2\nelse:\n    b = 3\n");
    CHECK(lines.at(1).technical == "Tests `a`. If false, control moves to the `elif` on line 3.");
    CHECK(lines.at(3).beginner.starts_with("Reached only if every answer above was no."));
    CHECK(lines.at(3).technical.ends_with("control moves to the `else` on line 5."));
}

TEST_CASE("explain: loops") {
    CHECK(plain("for i in range(5):\n    pass\n") ==
          "Starts a loop. `i` counts up from `0` and stops before `5`.");
    CHECK(plain("for i, x in enumerate(names):\n    pass\n").contains("`i` is the position"));
    CHECK(plain("for x in names:\n    pass\n").contains("goes through `names` one item at a time"));
    CHECK(plain("while True:\n    pass\n").contains("repeats forever"));
    // This range belongs to the program, so the built-in meaning does not apply.
    CHECK(explain("def range(n): return [n]\nfor i in range(5):\n    pass\n")
              .at(2).beginner.contains("one item at a time"));
}

TEST_CASE("explain: break and continue name their own loop") {
    const auto lines = explain(sample("03_nested_loops.py"));
    CHECK(lines.at(4).beginner == "Skips the rest of this round and goes back to the loop on line 2.");
    CHECK(lines.at(6).beginner == "Leaves the loop that starts on line 2, right away.");
    CHECK(lines.at(9).beginner == "Leaves the loop that starts on line 1, right away.");
}

TEST_CASE("explain: functions, their calls, and recursion") {
    const auto lines = explain("def f(n, *more):\n    return f(n - 1)\n\nf(3)\nx = f(4)\n");
    CHECK(lines.at(1).beginner ==
          "Makes a function called `f`, to use later. It is given `n` and `more`.");
    CHECK(lines.at(2).beginner.contains("the function calls itself"));
    CHECK(lines.at(4).beginner == "Runs the function `f` from line 1 with `3`.");
    CHECK(lines.at(5).beginner ==
          "Runs the function `f` from line 1 with `4`, and stores what it gives back in `x`.");
    // Made twice, so the rules do not claim to know which one runs.
    CHECK(explain("def g(): pass\ndef g(): pass\ng()\n").at(3).beginner == "Runs `g()`.");
}

TEST_CASE("explain: statements that share a line are explained together") {
    CHECK(plain("a = 1; b = 2") == "Sets `a` to `1`. Sets `b` to `2`.");
}

TEST_CASE("explain: a backtick or a very long value does not spoil the sentence") {
    CHECK(std::ranges::count(plain("t = \"a ` b\""), '`') == 2);
    CHECK(plain("t = \"" + std::string(500, 'x') + "\"").size() < 200);
}

TEST_CASE("examples: all have a summary and an explanation for every line") {
    const auto examples = ce::loadExamples(std::string(PROJECT_DIR) + "/data/examples");
    REQUIRE(examples.size() >= 3);
    for (const ce::Example& example : examples) {
        CAPTURE(example.title);
        CHECK_FALSE(example.summary.beginner.empty());
        CHECK_FALSE(example.summary.technical.empty());
        CHECK(example.lines.size() == chartOf(example.code).lines.size());
        CHECK(ce::findExample(examples, example.code + "\n\n") == &example);
    }
    CHECK(ce::findExample(examples, examples[0].code + "x = 1\n") == nullptr);
}

TEST_CASE("examples: a file that misses a line is refused, with its name") {
    const auto folder = std::filesystem::temp_directory_path() / "code-explainer-test-examples";
    std::filesystem::create_directories(folder);
    std::ofstream(folder / "bad.py") << "x = 1\ny = 2\n";
    std::ofstream(folder / "bad.json")
        << R"({"title":"t","beginner":{"summary":"s","lines":[{"line":1,"explanation":"a"}]},)"
        << R"("technical":{"summary":"s","lines":[{"line":1,"explanation":"a"}]}})";
    std::string message;
    try {
        ce::loadExamples(folder);
    } catch (const std::runtime_error& e) {
        message = e.what();
    }
    std::filesystem::remove_all(folder);
    CHECK(message.contains("bad.py"));
    CHECK(message.contains("line 2 has no explanation"));
}
