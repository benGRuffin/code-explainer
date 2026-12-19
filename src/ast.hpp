// The syntax tree. A program is a list of statements, and a compound statement
// such as `if` or `for` owns the statements inside it, so the tree nests the
// same way the Python code does.
//
// Expressions are checked for correct syntax but not stored as trees. The
// flowchart only needs a few facts about each one, kept in ExprFacts.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace ce {

struct LineSpan {
    int first = 0;
    int last = 0;
};

struct ExprFacts {
    std::vector<std::string> calls; // dotted names of everything called
    std::optional<bool> constant;   // set for True, False, 0, 1, ... only
};

enum class StmtKind {
    Simple,       // assignment, call, import, pass, ...
    Docstring,    // a string standing alone: documentation, not an action
    If,
    While,
    For,
    With,
    FunctionDef,
    ClassDef,
    Return,
    Break,
    Continue,
    Raise,
    Try,
    Match,
};

struct Stmt;

// A header line with the block it controls. An `if` has one clause for `if` and
// one for each `elif`. A `try` has one for each handler. A loop has just one.
struct Clause {
    LineSpan header;
    std::string text;         // the header without its colon
    ExprFacts facts;
    bool executable = true;   // false for `try:` and `finally:`, which do nothing
    std::vector<Stmt> body;
};

struct Stmt {
    StmtKind kind = StmtKind::Simple;
    LineSpan header;           // lines of the statement, or of its header
    int lastLine = 0;          // last line including the block
    std::string text;          // source on one line, without the colon
    ExprFacts facts;

    std::vector<Clause> clauses; // empty for simple statements
    std::vector<Stmt> orelse;    // the `else` block, if any
    int elseLine = 0;            // 0 when there is no `else`

    std::string name;            // functions and classes
    std::string parameters;      // functions: the text between the brackets
    std::string bases;           // classes: the text between the brackets
    bool isAsync = false;
    bool isGenerator = false;    // functions: contains `yield`
};

struct Program {
    std::string source;        // with \n line endings
    std::vector<Stmt> body;
    int lineCount = 0;
};

} // namespace ce
