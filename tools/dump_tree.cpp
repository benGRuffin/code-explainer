// Prints the statement tree of Python files, one block of text per file. It is
// used only by tools/compare_with_python.py, which checks this parser against
// the real Python parser.
//
// Input on stdin: one file path per line.
// Output per file: "FILE <path>", then "ERROR <line> <message>" or one line
// "<depth> <kind> <first line> <last line>" for each statement.

#include "parser.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

namespace {

const char* kindName(ce::StmtKind kind) {
    switch (kind) {
        case ce::StmtKind::Simple:
        case ce::StmtKind::Docstring: return "simple";
        case ce::StmtKind::If: return "if";
        case ce::StmtKind::While: return "while";
        case ce::StmtKind::For: return "for";
        case ce::StmtKind::With: return "with";
        case ce::StmtKind::FunctionDef: return "def";
        case ce::StmtKind::ClassDef: return "class";
        case ce::StmtKind::Return: return "return";
        case ce::StmtKind::Break: return "break";
        case ce::StmtKind::Continue: return "continue";
        case ce::StmtKind::Raise: return "raise";
        case ce::StmtKind::Try: return "try";
        case ce::StmtKind::Match: return "match";
    }
    return "?";
}

void print(const std::vector<ce::Stmt>& body, int depth) {
    for (const ce::Stmt& s : body) {
        std::cout << depth << ' ' << kindName(s.kind) << ' ' << s.header.first << ' ' << s.lastLine
                  << '\n';
        for (std::size_t i = 0; i < s.clauses.size(); ++i) {
            if (i > 0) std::cout << depth << " clause " << s.clauses[i].header.first << " 0\n";
            print(s.clauses[i].body, depth + 1);
        }
        if (!s.orelse.empty()) {
            std::cout << depth << " else 0 0\n";
            print(s.orelse, depth + 1);
        }
    }
}

} // namespace

int main() {
    std::ios::sync_with_stdio(false);
    std::string path;
    while (std::getline(std::cin, path)) {
        if (!path.empty() && path.back() == '\r') path.pop_back();
        std::ifstream in(path, std::ios::binary);
        const std::string source{std::istreambuf_iterator<char>(in), {}};
        std::cout << "FILE " << path << '\n';
        try {
            print(ce::parseProgram(source).body, 0);
        } catch (const ce::SyntaxError& e) {
            std::cout << "ERROR " << e.line() << ' ' << e.what() << '\n';
        }
    }
}
