// The Mermaid text and the JSON that the page receives.
#include "api.hpp"
#include "helpers.hpp"
#include "mermaid.hpp"
#include "text.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <set>

using nlohmann::json;

namespace {

json analyze(const std::string& source) { return json::parse(ce::analyzeToJson(source)); }

std::string mermaidOf(const std::string& source) {
    return analyze(source)["graphs"][0]["mermaid"].get<std::string>();
}

} // namespace

TEST_CASE("mermaid: the text holds each node, each edge and the back edge") {
    const std::string text = mermaidOf(sample("02_for_accumulator.py"));
    CHECK(text.starts_with("flowchart TD\n"));
    CHECK(text.contains("g0n0([\"Start\"])"));
    CHECK(text.contains("g0n3{{\"for price in #91;3#44; 5#44; 8#93;\"}}"));
    CHECK(text.contains("g0n3 -->|next| g0n4\n"));
    CHECK(text.contains("g0n4 -.->|repeat| g0n3\n"));
    CHECK(text.contains("g0n3 -->|done| g0n5\n"));
}

TEST_CASE("mermaid: code cannot break out of its label") {
    for (const char* code : {
             "x = \"] --> hack; click g0n0 call alert()\"\n",
             "x = \"<img src=x onerror=alert(1)>\"\n",
             "x = '`**bold**` %%{init: {}}%% $$x$$ #quot; #35;'\n",
             "x = \"a\\nb\" # comment\n",
             "x = '''two\nlines'''\n",
         }) {
        CAPTURE(code);
        const std::string text = mermaidOf(code);
        // The statement's own line: g0n2[["..."]] or g0n2["..."].
        const std::size_t start = text.find("  g0n2[\"") + 8;
        const std::string label = text.substr(start, text.find('\n', start) - start - 2);
        CHECK(label.find_first_of("\"<>[](){}`*%$|\\&\n") == std::string::npos);
    }
}

TEST_CASE("text: long labels are cut between letters, never inside one") {
    CHECK(ce::clip("h\xC3\xA9llo", 2) == "h\xC3\xA9\xE2\x80\xA6");
    CHECK(ce::clip("h\xC3\xA9", 2) == "h\xC3\xA9");
    CHECK(ce::clip("", 5).empty());
}

TEST_CASE("api 4: empty input is friendly, not an error") {
    for (const char* source : {"", "\n\n", "   \n", "# only a comment\n"}) {
        const json j = analyze(source);
        CHECK(j["ok"] == true);
        CHECK(j["empty"] == true);
    }
}

TEST_CASE("api 5: one line of code, and ten levels of nesting") {
    const json one = analyze("print(\"hi\")");
    CHECK(one["lines"].size() == 1);
    CHECK(one["graphs"][0]["complexity"] == 1);

    const json ten = analyze(sample("05_ten_levels.py"));
    CHECK(ten["ok"] == true);
    CHECK(ten["lines"].size() == 12);
    CHECK(ten["graphs"][0]["complexity"] == 11);
}

TEST_CASE("api 6: a syntax error names its line") {
    const json j = analyze(sample("06_syntax_error.py"));
    CHECK(j["ok"] == false);
    CHECK(j["error"]["line"] == 3);
    CHECK(j["error"]["message"].get<std::string>().contains("expected ':'"));
    CHECK_FALSE(ce::isValidCode(sample("06_syntax_error.py")));
}

TEST_CASE("api: too much code is refused with a message") {
    std::string source;
    for (int i = 0; i < 2002; ++i) source += "x = 1\n";
    CHECK(analyze(source)["error"]["message"].get<std::string>().contains("too long"));
}

TEST_CASE("api: bytes that are not text do not crash it") {
    for (const std::string& source : {std::string("x = \xFF\xFE\n"), std::string("\0\0", 2),
                                      std::string("x = '\xC3'\n"), std::string("\xE2\x80")}) {
        CHECK_NOTHROW(analyze(source));
    }
}

TEST_CASE("api: every line links to one node, and that node links back to the line") {
    for (const char* name : {"01_if_else.py", "02_for_accumulator.py", "03_nested_loops.py",
                             "05_ten_levels.py", "07_try_except.py", "09_after_return.py"}) {
        CAPTURE(name);
        const json j = analyze(sample(name));
        std::set<int> seen;
        for (const json& line : j["lines"]) {
            const int number = line["line"];
            CHECK(seen.insert(number).second);
            CHECK(j["nodeOfLine"][std::to_string(number)] == line["node"]);
            int owners = 0;
            for (const json& g : j["graphs"]) {
                for (const json& n : g["nodes"]) {
                    if (n["id"] != line["node"]) continue;
                    ++owners;
                    CHECK(std::ranges::count(n["lines"].get<std::vector<int>>(), number) == 1);
                }
            }
            CHECK(owners == 1);
        }
    }
}

namespace {

// The quickest of five tries, in milliseconds, so that other programs running on
// the computer disturb the result less.
double millisecondsFor(const std::string& source) {
    double best = 1e9;
    for (int i = 0; i < 5; ++i) {
        const auto start = std::chrono::steady_clock::now();
        analyze(source);
        const std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - start;
        best = std::min(best, time.count());
    }
    return best;
}

} // namespace

TEST_CASE("speed: a 50-line function takes far less than 5 seconds") {
    const std::string source = sample("10_fifty_lines.py");
    REQUIRE(std::ranges::count(source, '\n') >= 50);
    const double time = millisecondsFor(source);
    CHECK(time < 5000);
    MESSAGE("50-line function: " << time << " ms");
}

TEST_CASE("speed: twice the code takes about twice the time") {
    const std::string block = "for i in items:\n    if i > 3:\n        total = total + i\n"
                              "    else:\n        continue\n";
    std::string source;
    double previous = 0;
    int lines = 0;
    for (const int size : {250, 500, 1000, 2000}) {
        for (; lines < size; lines += 5) source += block;
        const double time = millisecondsFor(source);
        MESSAGE(lines << " lines: " << time << " ms");
        // Quadratic growth would be four times as long. The room above two is for
        // noise on a busy computer.
        if (previous > 0) CHECK(time < 3.5 * previous);
        previous = time;
    }
}
