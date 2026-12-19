// Turns Python source text into a list of tokens.
//
// Python uses indentation instead of braces, so the lexer keeps a STACK of the
// indentation levels we are inside. A deeper line pushes a level and emits
// Indent; a shallower line pops levels and emits one Dedent for each.
// A second stack holds open brackets, because a newline inside brackets does
// not end a statement.
#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace ce {

// Thrown for anything that is not valid Python. Always knows its line.
class SyntaxError : public std::runtime_error {
public:
    SyntaxError(int line, int column, const std::string& message)
        : std::runtime_error(message), line_(line), column_(column) {}
    int line() const { return line_; }
    int column() const { return column_; }

private:
    int line_;
    int column_;
};

enum class Tok {
    Name,
    Keyword,
    Number,
    String,       // a whole string literal that has no {fields}
    FStringStart, // f" ... then field tokens ... then FStringEnd
    FStringEnd,
    FieldOpen,    // { inside an f-string
    FieldClose,   // } inside an f-string
    FieldConvert, // ! inside an f-string field, as in {x!r}
    FieldSpec,    // : inside an f-string field, as in {x:.2f}
    Op,
    Newline,      // end of a statement line
    Indent,
    Dedent,
    Error,        // the lexer could not go on; text is in LexResult::errorText
    End,
};

struct Token {
    Tok type = Tok::End;
    std::string_view text;  // points into the source given to tokenize()
    int line = 0;           // 1-based
    int column = 0;         // 1-based, in bytes
    int lastLine = 0;       // differs from line for a multi-line string
    std::size_t begin = 0;  // offsets into the source
    std::size_t end = 0;
};

struct LexResult {
    std::vector<Token> tokens;         // always ends with End or Error
    std::vector<std::size_t> unclosed; // token indexes of brackets never closed
    std::string errorText;             // message for the Error token, if any
};

// Converts \r\n and \r to \n and drops a leading byte-order mark.
std::string normalizeNewlines(std::string_view source);

// `source` must outlive the result, because tokens point into it. Problems do
// not throw here: they become an Error token, so that an earlier mistake found
// by the parser is reported first.
LexResult tokenize(std::string_view source);

bool isKeyword(std::string_view word);

} // namespace ce
