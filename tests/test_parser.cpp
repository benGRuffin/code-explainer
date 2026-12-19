// Tokenizer and parser tests. The wide check against Python's own parser is
// tools/compare_with_python.py; these are the cases worth reading.
#include "lexer.hpp"
#include "parser.hpp"

#include <doctest/doctest.h>

#include <string>
#include <vector>

namespace {

// The error from parsing `source`, as "line: message", or "valid".
std::string errorOf(const std::string& source) {
    try {
        ce::parseProgram(source);
        return "valid";
    } catch (const ce::SyntaxError& e) {
        return std::to_string(e.line()) + ": " + e.what();
    }
}

int count(const ce::LexResult& r, ce::Tok type) {
    int n = 0;
    for (const ce::Token& t : r.tokens) n += t.type == type ? 1 : 0;
    return n;
}

std::string repeat(const std::string& s, int times) {
    std::string out;
    for (int i = 0; i < times; ++i) out += s;
    return out;
}

} // namespace

TEST_CASE("lexer: one dedent is made for every block that closes") {
    const auto r = ce::tokenize("if a:\n  if b:\n    c\nd\n");
    CHECK(count(r, ce::Tok::Indent) == 2);
    CHECK(count(r, ce::Tok::Dedent) == 2);
}

TEST_CASE("lexer: blank lines, comments and brackets do not change blocks") {
    const auto r = ce::tokenize("x = [1,\n        2]\n\n    # note\ny = 3\n");
    CHECK(count(r, ce::Tok::Indent) == 0);
    CHECK(count(r, ce::Tok::Newline) == 2);
}

TEST_CASE("parser: Windows, old Mac and Unix line endings give the same lines") {
    for (const char* source : {"a = 1\nb = 2\n", "a = 1\r\nb = 2\r\n", "a = 1\rb = 2\r"}) {
        const ce::Program p = ce::parseProgram(source);
        REQUIRE(p.body.size() == 2);
        CHECK(p.body[1].header.first == 2);
    }
}

TEST_CASE("parser: elif stays in the same statement as its if") {
    const ce::Program p = ce::parseProgram("if a:\n  x\nelif b:\n  y\nelse:\n  z\n");
    REQUIRE(p.body.size() == 1);
    const ce::Stmt& s = p.body[0];
    CHECK(s.clauses.size() == 2);
    CHECK(s.clauses[1].header.first == 3);
    CHECK(s.elseLine == 5);
    CHECK(s.orelse.size() == 1);
}

TEST_CASE("parser: a statement over several lines knows its first and last line") {
    const ce::Program p = ce::parseProgram("total = add(1,\n            2,\n            3)\n");
    CHECK(p.body[0].header.first == 1);
    CHECK(p.body[0].header.last == 3);
    CHECK(p.body[0].text == "total = add(1, 2, 3)");
    CHECK(p.body[0].facts.calls == std::vector<std::string>{"add"});
}

TEST_CASE("parser: calls inside f-strings are found") {
    const ce::Program p = ce::parseProgram("print(f\"area: {area(w, h):.2f}\")\n");
    CHECK(p.body[0].facts.calls == std::vector<std::string>{"print", "area"});
    CHECK(p.body[0].text == "print(f\"area: {area(w, h):.2f}\")");
}

TEST_CASE("parser: words such as match and type are still ordinary names") {
    CHECK(errorOf("match = 3\nprint(match)\ntype = match\nmatch[0] = 1\nmatch(x)\n") == "valid");
}

TEST_CASE("parser: errors name the line and say what to do") {
    CHECK(errorOf("x = 1\nif x > 0\n    print(x)\n") ==
          "2: expected ':' to finish this 'if' line, but found the end of the line");
    CHECK(errorOf("a = 1\nprint('hi'\nb = 2\n") == "2: this '(' is never closed");
    CHECK(errorOf("if x = 3:\n    pass\n") ==
          "1: use '==' to compare two values; a single '=' assigns a value");
    CHECK(errorOf("def f():\nreturn 1\n") ==
          "2: expected an indented block after the 'def' on line 1");
    CHECK(errorOf("while True:\n    x = 1\n  y = 2\n") ==
          "3: this line's indentation does not match any block above it");
    CHECK(errorOf("break\n") == "1: 'break' can only be used inside a loop");
    CHECK(errorOf("for i in x:\n  def f():\n    break\n") ==
          "3: 'break' can only be used inside a loop");
    CHECK(errorOf("print \"hi\"\n") == "1: print needs brackets in Python 3, as in print(\"hello\")");
    CHECK(errorOf("name = \xE2\x80\x9CSam\xE2\x80\x9D\n") ==
          "1: this is a curly quote from a document; use a plain ' or \" instead");
}

TEST_CASE("parser: the first mistake in the file is the one reported") {
    CHECK(errorOf("if x\n    y\nz = 'never closed\n").starts_with("1:"));
}

TEST_CASE("parser: extreme nesting is refused, not a crash") {
    CHECK(errorOf("x = " + repeat("(", 90) + "1" + repeat(")", 90) + "\n") == "valid");
    CHECK(errorOf("x = " + repeat("(", 50000) + "1" + repeat(")", 50000)) ==
          "1: this expression is nested too deeply");
    CHECK(errorOf("x = " + repeat("not ", 50000) + "1") ==
          "1: this expression is nested too deeply");
    CHECK(errorOf("x = " + repeat("-", 50000) + "1") == "1: this expression is nested too deeply");
    // A long chain is wide, not deep, so it must work.
    CHECK(errorOf("x = 1" + repeat(" + 1", 20000) + "\n") == "valid");

    std::string deep;
    for (int i = 0; i < 99; ++i) deep += repeat(" ", i) + "if x:\n";
    CHECK(errorOf(deep + repeat(" ", 99) + "y\n") == "valid");
    for (int i = 99; i < 150; ++i) deep += repeat(" ", i) + "if x:\n";
    CHECK(errorOf(deep + repeat(" ", 150) + "y\n") == "101: too many levels of indentation");
}
