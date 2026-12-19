#include "lexer.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <unordered_set>
#include <utility>

namespace ce {
namespace {

constexpr int kMaxIndentLevels = 100;  // the same limit Python uses
constexpr int kMaxFStringDepth = 20;
constexpr int kTabWidth = 8;

bool isDigit(char c) { return c >= '0' && c <= '9'; }

bool isNameStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           static_cast<unsigned char>(c) >= 0x80;
}

bool isNameChar(char c) { return isNameStart(c) || isDigit(c); }

// Characters outside ASCII that look like code but are not allowed in names.
// The usual cause is pasting from a document that changed the quote marks.
bool isForbiddenCodePoint(std::uint32_t cp) {
    constexpr std::array<std::pair<std::uint32_t, std::uint32_t>, 10> ranges{{
        {0x80, 0xA9}, {0xAB, 0xB4}, {0xB6, 0xB6}, {0xB8, 0xB9}, {0xBB, 0xBF},
        {0x2000, 0x203E}, {0x2041, 0x2053}, {0x2190, 0x2BFF},
        {0x3000, 0x3004}, {0x1F000, 0x1FAFF},
    }};
    if (cp == 0xD7 || cp == 0xF7 || cp == 0xFEFF) return true;
    return std::ranges::any_of(
        ranges, [cp](const auto& r) { return cp >= r.first && cp <= r.second; });
}

struct OpenBracket {
    char symbol;
    int line;
    std::size_t tokenIndex;
};

class Lexer {
public:
    explicit Lexer(std::string_view source) : src_(source) {}

    LexResult run() {
        try {
            while (pos_ < src_.size()) {
                if (atLineStart_) {
                    if (!readIndentation()) continue;  // a blank or comment line
                }
                readToken();
            }
            finish();
        } catch (const SyntaxError& e) {
            result_.errorText = e.what();
            Token t;
            t.type = Tok::Error;
            t.line = t.lastLine = e.line();
            t.column = e.column();
            t.begin = t.end = std::min(pos_, src_.size());
            result_.tokens.push_back(t);
        }
        for (const OpenBracket& b : brackets_) result_.unclosed.push_back(b.tokenIndex);
        return std::move(result_);
    }

private:
    char peek(std::size_t ahead = 0) const {
        return pos_ + ahead < src_.size() ? src_[pos_ + ahead] : '\0';
    }
    int column() const { return static_cast<int>(pos_ - lineBegin_) + 1; }

    [[noreturn]] void fail(const std::string& message) const {
        throw SyntaxError(line_, column(), message);
    }

    void newLine() {  // call just after stepping over '\n'
        ++line_;
        lineBegin_ = pos_;
    }

    void push(Tok type, std::size_t begin, int line, int col) {
        Token t;
        t.type = type;
        t.text = src_.substr(begin, pos_ - begin);
        t.line = line;
        t.column = col;
        t.lastLine = line_;
        t.begin = begin;
        t.end = pos_;
        result_.tokens.push_back(t);
    }

    void pushMark(Tok type) { push(type, pos_, line_, column()); }

    // Measures the spaces at the start of a line and updates the indent stack.
    // Returns false when the line holds no code, so it must not affect blocks.
    bool readIndentation() {
        int width = 0;      // tabs jump to the next multiple of 8
        int strictWidth = 0; // tabs count as 1; used to detect unclear mixing
        for (;; ++pos_) {
            const char c = peek();
            if (c == ' ') {
                ++width;
                ++strictWidth;
            } else if (c == '\t') {
                width = (width / kTabWidth + 1) * kTabWidth;
                ++strictWidth;
            } else if (c == '\f') {
                width = strictWidth = 0;
            } else {
                break;
            }
        }
        if (pos_ >= src_.size()) return false;
        if (peek() == '#') skipComment();
        if (pos_ >= src_.size()) return false;
        if (peek() == '\n') {
            ++pos_;
            newLine();
            return false;
        }

        atLineStart_ = false;
        if (width == indents_.back().width) {
            checkTabs(strictWidth == indents_.back().strictWidth);
        } else if (width > indents_.back().width) {
            checkTabs(strictWidth > indents_.back().strictWidth);
            if (indents_.size() >= kMaxIndentLevels) fail("too many levels of indentation");
            indents_.push_back({width, strictWidth});
            pushMark(Tok::Indent);
        } else {
            while (width < indents_.back().width) {
                indents_.pop_back();
                pushMark(Tok::Dedent);
            }
            if (width != indents_.back().width) {
                fail("this line's indentation does not match any block above it");
            }
            checkTabs(strictWidth == indents_.back().strictWidth);
        }
        return true;
    }

    struct Indent {
        int width;
        int strictWidth;
    };

    void checkTabs(bool consistent) const {
        if (!consistent) fail("tabs and spaces are mixed in this line's indentation");
    }

    void skipComment() {
        while (pos_ < src_.size() && src_[pos_] != '\n') ++pos_;
    }

    // Reads one token, or skips one piece of white space.
    void readToken() {
        const char c = peek();
        if (c == ' ' || c == '\t' || c == '\f') {
            ++pos_;
        } else if (c == '#') {
            skipComment();
        } else if (c == '\n') {
            if (brackets_.empty()) {
                push(Tok::Newline, pos_, line_, column());
                atLineStart_ = true;
            }
            ++pos_;
            newLine();
        } else if (c == '\\') {
            if (peek(1) != '\n') fail("a backslash must be the last character on its line");
            pos_ += 2;
            if (pos_ >= src_.size()) fail("the code ends after a backslash");
            newLine();
        } else if (isNameStart(c)) {
            if (!readStringWithPrefix()) readName();
        } else if (isDigit(c) || (c == '.' && isDigit(peek(1)))) {
            readNumber();
        } else if (c == '"' || c == '\'') {
            readString(pos_, "");
        } else {
            readOperator();
        }
    }

    bool readStringWithPrefix() {
        std::size_t n = 0;
        std::string prefix;
        while (n < 3 && isNameStart(peek(n))) prefix += static_cast<char>(peek(n++) | 0x20);
        if (n > 2 || (peek(n) != '"' && peek(n) != '\'')) return false;
        static const std::unordered_set<std::string_view> allowed{
            "r", "u", "b", "f", "br", "rb", "fr", "rf"};
        if (!allowed.contains(prefix)) return false;
        const std::size_t begin = pos_;
        pos_ += n;
        readString(begin, prefix);
        return true;
    }

    void readString(std::size_t begin, const std::string& prefix) {
        const int startLine = line_;
        const int startCol = static_cast<int>(begin - lineBegin_) + 1;
        const char quote = peek();
        const bool triple = peek(1) == quote && peek(2) == quote;
        pos_ += triple ? 3 : 1;

        if (prefix.contains('f')) {
            push(Tok::FStringStart, begin, startLine, startCol);
            readFStringBody(quote, triple, prefix.contains('r'), startLine, startCol);
            return;
        }
        while (!atStringEnd(quote, triple)) {
            checkStringGoesOn(triple, startLine, startCol);
            if (peek() == '\\' && pos_ + 1 < src_.size()) {
                if (!prefix.contains('r')) checkEscape(prefix.contains('b'), startLine, startCol);
                ++pos_;
            }
            if (src_[pos_++] == '\n') newLine();
        }
        pos_ += triple ? 3 : 1;
        push(Tok::String, begin, startLine, startCol);
    }

    // Checks codes such as \x41 and \u00e9. A Windows path like "C:\Users" often
    // starts one by accident, and Python refuses to run the file.
    void checkEscape(bool bytes, int startLine, int startCol) const {
        const char kind = peek(1);
        std::size_t needed = 0;
        if (kind == 'x') needed = 2;
        if (kind == 'u' && !bytes) needed = 4;
        if (kind == 'U' && !bytes) needed = 8;
        bool good = bytes || kind != 'N' || peek(2) == '{';
        std::uint32_t value = 0;
        for (std::size_t i = 0; i < needed && good; ++i) {
            const char c = peek(2 + i);
            const char low = static_cast<char>(c | 0x20);
            good = isDigit(c) || (low >= 'a' && low <= 'f');
            value = value * 16 + static_cast<std::uint32_t>(isDigit(c) ? c - '0' : low - 'a' + 10);
        }
        if (!good || value > 0x10FFFF) {
            throw SyntaxError(startLine, startCol,
                              std::format("'\\{}' in this string starts a character code that is "
                                          "not complete; for a file path, put an r before the "
                                          "opening quote",
                                          kind));
        }
    }

    bool atStringEnd(char quote, bool triple) const {
        if (pos_ >= src_.size() || peek() != quote) return false;
        return !triple || (peek(1) == quote && peek(2) == quote);
    }

    void checkStringGoesOn(bool triple, int startLine, int startCol) const {
        if (pos_ >= src_.size() || (!triple && peek() == '\n')) {
            throw SyntaxError(startLine, startCol,
                              triple ? "this triple-quoted string is never closed"
                                     : "this string is missing its closing quote");
        }
    }

    // An f-string holds ordinary code inside {braces}, so its fields go back
    // through readToken(). That is mutual recursion, so it has a depth limit.
    void readFStringBody(char quote, bool triple, bool raw, int startLine, int startCol) {
        if (++fstringDepth_ > kMaxFStringDepth) fail("f-strings are nested too deeply");
        while (!atStringEnd(quote, triple)) {
            checkStringGoesOn(triple, startLine, startCol);
            const char c = peek();
            if ((c == '{' || c == '}') && peek(1) == c) {
                pos_ += 2;
            } else if (c == '{') {
                readField(quote, triple, startLine, startCol);
            } else if (c == '}') {
                fail("f-string: a single '}' is not allowed");
            } else if (c == '\\' && !raw && peek(1) == 'N' && peek(2) == '{') {
                while (pos_ < src_.size() && peek() != '}' && peek() != '\n') ++pos_;
                if (peek() == '}') ++pos_;
            } else {
                // A raw or ordinary backslash hides the next character, but never a brace.
                if (c == '\\' && pos_ + 1 < src_.size() && peek(1) != '{' && peek(1) != '}') {
                    if (!raw) checkEscape(false, startLine, startCol);
                    ++pos_;
                }
                if (src_[pos_++] == '\n') newLine();
            }
        }
        const std::size_t begin = pos_;
        const int col = column();
        pos_ += triple ? 3 : 1;
        push(Tok::FStringEnd, begin, line_, col);
        --fstringDepth_;
    }

    void pushOne(Tok type) {
        const std::size_t begin = pos_;
        const int col = column();
        ++pos_;
        push(type, begin, line_, col);
    }

    void readField(char quote, bool triple, int startLine, int startCol) {
        if (++fstringDepth_ > kMaxFStringDepth) fail("f-strings are nested too deeply");
        pushOne(Tok::FieldOpen);
        // While this entry is on the stack, newlines do not end the statement.
        brackets_.push_back({'{', line_, result_.tokens.size() - 1});
        const std::size_t depth = brackets_.size();
        bool inSpec = false;
        for (;;) {
            if (pos_ >= src_.size()) {
                throw SyntaxError(startLine, startCol, "f-string: '{' is never closed");
            }
            const char c = peek();
            const bool top = brackets_.size() == depth;
            if (inSpec) {
                if (c == '{') {
                    readField(quote, triple, startLine, startCol);
                } else if (c == '}') {
                    break;
                } else if (atStringEnd(quote, triple) || (c == '\n' && !triple)) {
                    throw SyntaxError(startLine, startCol, "f-string: '{' is never closed");
                } else {
                    if (src_[pos_++] == '\n') newLine();
                }
            } else if (top && c == '}') {
                break;
            } else if (top && c == ':') {
                pushOne(Tok::FieldSpec);
                inSpec = true;
            } else if (top && c == '!' && peek(1) != '=') {
                pushOne(Tok::FieldConvert);
            } else {
                readToken();
            }
        }
        brackets_.pop_back();
        pushOne(Tok::FieldClose);
        --fstringDepth_;
    }

    void readName() {
        const std::size_t begin = pos_;
        const int col = column();
        while (isNameChar(peek())) {
            if (static_cast<unsigned char>(peek()) >= 0x80) {
                readWideCharacter();
            } else {
                ++pos_;
            }
        }
        push(isKeyword(src_.substr(begin, pos_ - begin)) ? Tok::Keyword : Tok::Name, begin,
             line_, col);
    }

    void readWideCharacter() {
        const auto first = static_cast<unsigned char>(peek());
        const int length = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : first >= 0xC0 ? 2 : 1;
        std::uint32_t cp = length == 1 ? 0xFEFF : first & (0xFF >> (length + 1));
        for (int i = 1; i < length; ++i) {
            const auto next = static_cast<unsigned char>(peek(i));
            if ((next & 0xC0) != 0x80) fail("the code contains a character that is not text");
            cp = (cp << 6) | (next & 0x3F);
        }
        if (isForbiddenCodePoint(cp)) {
            const bool quoteLike = cp >= 0x2018 && cp <= 0x201F;
            fail(quoteLike ? "this is a curly quote from a document; use a plain ' or \" instead"
                           : std::format("the character U+{:04X} is not allowed here", cp));
        }
        pos_ += length;
    }

    void readDigits(auto accept) {
        bool lastWasDigit = false;
        while (accept(peek()) || (peek() == '_' && lastWasDigit)) {
            lastWasDigit = peek() != '_';
            ++pos_;
        }
        if (!lastWasDigit) fail("this number is not written correctly");
    }

    void readNumber() {
        const std::size_t begin = pos_;
        const int col = column();
        const char kind = static_cast<char>(peek(1) | 0x20);
        if (peek() == '0' && (kind == 'x' || kind == 'o' || kind == 'b')) {
            pos_ += 2;
            if (peek() == '_') ++pos_;
            readDigits([kind](char c) {
                if (kind == 'x') return isDigit(c) || ((c | 0x20) >= 'a' && (c | 0x20) <= 'f');
                return c >= '0' && c <= (kind == 'o' ? '7' : '1');
            });
            if (isDigit(peek())) fail("this number has a digit that is too large");
        } else {
            readDecimal(begin);
        }
        // Python allows `1if x else 2`, but not `1abc`.
        if (isNameStart(peek())) {
            std::size_t n = 0;
            while (isNameChar(peek(n))) ++n;
            static const std::unordered_set<std::string_view> mayFollow{
                "and", "else", "for", "if", "in", "is", "not", "or"};
            if (!mayFollow.contains(src_.substr(pos_, n))) {
                fail("a name cannot start with a number");
            }
        }
        push(Tok::Number, begin, line_, col);
    }

    void readDecimal(std::size_t begin) {
        bool isWhole = true;
        if (peek() != '.') readDigits(isDigit);
        const std::string_view whole = src_.substr(begin, pos_ - begin);
        if (peek() == '.') {
            isWhole = false;
            ++pos_;
            if (isDigit(peek())) readDigits(isDigit);
        }
        if (peek() == 'e' || peek() == 'E') {
            const std::size_t sign = (peek(1) == '+' || peek(1) == '-') ? 1 : 0;
            if (isDigit(peek(1 + sign))) {
                isWhole = false;
                pos_ += 1 + sign;
                readDigits(isDigit);
            }
        }
        if (peek() == 'j' || peek() == 'J') {
            isWhole = false;
            ++pos_;
        }
        if (isWhole && whole.size() > 1 && whole[0] == '0' &&
            whole.find_first_not_of("0_") != std::string_view::npos) {
            fail("a whole number cannot start with 0");
        }
    }

    void readOperator() {
        static constexpr std::array<std::string_view, 24> longOps{
            "**=", "//=", ">>=", "<<=", "...", "!=", "->", ":=", "==", "<=", ">=", "+=", "-=",
            "*=",  "/=",  "%=",  "&=",  "|=",  "^=", "@=", "**", "//", ">>", "<<"};
        const std::size_t begin = pos_;
        const int col = column();
        const std::string_view rest = src_.substr(pos_);
        for (std::string_view op : longOps) {
            if (rest.starts_with(op)) {
                pos_ += op.size();
                push(Tok::Op, begin, line_, col);
                return;
            }
        }
        const char c = peek();
        if (std::string_view("+-*/%@&|^~<>()[]{},:.;=").find(c) == std::string_view::npos) {
            if (c == '\0') fail("the code contains a character that is not text");
            fail(std::format("'{}' is not used in Python like this", c));
        }
        ++pos_;
        if (c == '(' || c == '[' || c == '{') {
            brackets_.push_back({c, line_, result_.tokens.size()});
        } else if (c == ')' || c == ']' || c == '}') {
            closeBracket(c);
        }
        push(Tok::Op, begin, line_, col);
    }

    void closeBracket(char c) {
        --pos_;  // so an error points at the bracket itself
        if (brackets_.empty()) fail(std::format("this '{}' has no matching opening bracket", c));
        const OpenBracket open = brackets_.back();
        const char expected = open.symbol == '(' ? ')' : open.symbol == '[' ? ']' : '}';
        if (c != expected) {
            fail(std::format("this '{}' does not match the '{}' opened on line {}", c, open.symbol,
                             open.line));
        }
        brackets_.pop_back();
        ++pos_;
    }

    void finish() {
        if (!brackets_.empty()) {
            const Token& t = result_.tokens[brackets_.back().tokenIndex];
            throw SyntaxError(t.line, t.column, std::format("this '{}' is never closed", t.text));
        }
        if (!atLineStart_) pushMark(Tok::Newline);
        for (; indents_.size() > 1; indents_.pop_back()) pushMark(Tok::Dedent);
        pushMark(Tok::End);
    }

    std::string_view src_;
    std::size_t pos_ = 0;
    std::size_t lineBegin_ = 0;
    int line_ = 1;
    bool atLineStart_ = true;
    int fstringDepth_ = 0;
    std::vector<Indent> indents_{{0, 0}};  // stack of open indentation levels
    std::vector<OpenBracket> brackets_;    // stack of open brackets
    LexResult result_;
};

} // namespace

std::string normalizeNewlines(std::string_view source) {
    if (source.starts_with("\xEF\xBB\xBF")) source.remove_prefix(3);
    std::string out;
    out.reserve(source.size());
    for (std::size_t i = 0; i < source.size(); ++i) {
        if (source[i] != '\r') {
            out += source[i];
        } else {
            out += '\n';
            if (i + 1 < source.size() && source[i + 1] == '\n') ++i;
        }
    }
    return out;
}

LexResult tokenize(std::string_view source) { return Lexer(source).run(); }

bool isKeyword(std::string_view word) {
    static const std::unordered_set<std::string_view> words{
        "False", "None",   "True",  "and",    "as",   "assert", "async",  "await",    "break",
        "class", "continue", "def", "del",    "elif", "else",   "except", "finally",  "for",
        "from",  "global", "if",    "import", "in",   "is",     "lambda", "nonlocal", "not",
        "or",    "pass",   "raise", "return", "try",  "while",  "with",   "yield"};
    return words.contains(word);
}

} // namespace ce
