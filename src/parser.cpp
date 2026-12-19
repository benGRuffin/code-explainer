#include "parser.hpp"

#include <algorithm>
#include <format>
#include <unordered_set>
#include <utility>

namespace ce {
namespace {

// Each nested bracket costs several C++ stack frames, so very deep nesting is
// refused with a message instead of overflowing the stack.
constexpr int kMaxExpressionDepth = 100;

// What the parser remembers about an expression it has just read.
struct Value {
    bool target = false;            // may stand to the left of `=`
    bool single = false;            // a name, attribute or item, so `+=` is allowed
    bool starred = false;           // *rest
    std::optional<bool> constant{}; // known truth value
    std::string name{};             // dotted name such as "math.sqrt"
};

// What surrounds the statement being read. Decides if `return`, `break`,
// `yield` and `await` are allowed.
struct Context {
    enum class Kind { Module, Function, Class, Lambda };
    Kind kind = Kind::Module;
    bool isAsync = false;
    bool hasYield = false;
    int loops = 0;
};

class Parser {
public:
    explicit Parser(std::string_view source) {
        program_.source = normalizeNewlines(source);
        lex_ = tokenize(program_.source);
    }

    Program run() {
        contexts_.push_back({});
        while (cur().type != Tok::End) statement(program_.body);
        const std::string& s = program_.source;
        program_.lineCount = static_cast<int>(std::ranges::count(s, '\n')) +
                             (!s.empty() && s.back() != '\n' ? 1 : 0);
        return std::move(program_);
    }

private:
    // ---- token helpers ------------------------------------------------------

    const Token& at(std::size_t i) const {
        return lex_.tokens[std::min(i, lex_.tokens.size() - 1)];
    }
    const Token& cur() const { return at(pos_); }

    void advance() {
        const Token& t = cur();
        if (t.type == Tok::Error) fail("");
        if (t.type != Tok::Newline && t.type != Tok::Indent && t.type != Tok::Dedent) {
            lastLine_ = t.lastLine;
        }
        ++pos_;
    }

    static bool is(const Token& t, Tok type, std::string_view text) {
        return t.type == type && t.text == text;
    }
    bool isOp(std::string_view op) const { return is(cur(), Tok::Op, op); }
    bool isWord(std::string_view word) const { return is(cur(), Tok::Keyword, word); }
    bool isName(std::string_view name) const { return is(cur(), Tok::Name, name); }

    bool acceptOp(std::string_view op) {
        if (!isOp(op)) return false;
        advance();
        return true;
    }
    bool acceptWord(std::string_view word) {
        if (!isWord(word)) return false;
        advance();
        return true;
    }
    void expectOp(std::string_view op) {
        if (!acceptOp(op)) fail(std::format("expected '{}' but found {}", op, describe(cur())));
    }
    void expectCloser(std::string_view closer) {
        if (!acceptOp(closer)) {
            fail(std::format("expected ',' or '{}' but found {}", closer, describe(cur())));
        }
    }
    std::string expectName(std::string_view what) {
        if (cur().type != Tok::Name) {
            fail(std::format("expected {} but found {}", what, describe(cur())));
        }
        std::string name(cur().text);
        advance();
        return name;
    }

    static std::string describe(const Token& t) {
        switch (t.type) {
            case Tok::Newline: return "the end of the line";
            case Tok::Indent: return "extra indentation";
            case Tok::Dedent:
            case Tok::End: return "the end of the block";
            default: break;
        }
        const std::string text(t.text.substr(0, 30));
        return std::format("'{}'", text.substr(0, text.find('\n')));
    }

    [[noreturn]] void fail(const std::string& message) const { failAt(pos_, message); }

    // Chooses the most useful error. An unreadable token, or a bracket that is
    // never closed, is the real cause of whatever confused the parser after it.
    [[noreturn]] void failAt(std::size_t index, const std::string& message) const {
        const Token& t = at(index);
        if (t.type == Tok::Error) throw SyntaxError(t.line, t.column, lex_.errorText);
        for (auto it = lex_.unclosed.rbegin(); it != lex_.unclosed.rend(); ++it) {
            if (*it < index) {
                const Token& open = at(*it);
                throw SyntaxError(open.line, open.column,
                                  std::format("this '{}' is never closed", open.text));
            }
        }
        throw SyntaxError(t.line, t.column, message);
    }

    [[noreturn]] void unexpected() const {
        if (cur().type == Tok::Newline || cur().type == Tok::End) {
            fail("this line stops too early; something is missing at the end");
        }
        fail(std::format("{} was not expected here", describe(cur())));
    }

    // The source of tokens [first, last) on one line.
    std::string textOf(std::size_t first, std::size_t last) const {
        std::string out;
        for (std::size_t i = first; i < last; ++i) {
            if (i > first && at(i).begin > at(i - 1).end) out += gapBefore(i);
            out += at(i).text;
        }
        std::ranges::replace(out, '\n', ' ');
        return out;
    }

    // Between tokens there is white space, a comment or a line break, which all
    // become one space. Inside an f-string it is literal text, kept as it is.
    std::string gapBefore(std::size_t i) const {
        const Token& previous = at(i - 1);
        const bool literal = previous.type == Tok::FStringStart ||
                             previous.type == Tok::FieldClose || previous.type == Tok::FieldSpec;
        if (!literal) return " ";
        return program_.source.substr(previous.end, at(i).begin - previous.end);
    }

    // Saves where facts about expressions are recorded, and restores it after.
    class RecordFacts {
    public:
        RecordFacts(Parser& p, ExprFacts& facts)
            : parser_(p), saved_(std::exchange(p.facts_, &facts)) {}
        ~RecordFacts() { parser_.facts_ = saved_; }
        RecordFacts(const RecordFacts&) = delete;
        RecordFacts& operator=(const RecordFacts&) = delete;

    private:
        Parser& parser_;
        ExprFacts* saved_;
    };

    // Counts how deeply the current expression is nested.
    class Deeper {
    public:
        explicit Deeper(Parser& p) : parser_(p) {
            if (p.depth_ >= kMaxExpressionDepth) p.fail("this expression is nested too deeply");
            ++p.depth_;
        }
        ~Deeper() { --parser_.depth_; }
        Deeper(const Deeper&) = delete;
        Deeper& operator=(const Deeper&) = delete;

    private:
        Parser& parser_;
    };

    // ---- statements ---------------------------------------------------------

    void statement(std::vector<Stmt>& out) {
        const Token& t = cur();
        if (t.type == Tok::Indent) fail("this line is indented, but it is not inside a block");
        if (t.type == Tok::Keyword) {
            if (t.text == "if") return out.push_back(ifStatement());
            if (t.text == "while") return out.push_back(whileStatement());
            if (t.text == "for") return out.push_back(forStatement(pos_));
            if (t.text == "with") return out.push_back(withStatement(pos_));
            if (t.text == "try") return out.push_back(tryStatement());
            if (t.text == "def") return out.push_back(functionDef(pos_, false));
            if (t.text == "class") return out.push_back(classDef(pos_));
            if (t.text == "async") return out.push_back(asyncStatement());
            if (t.text == "elif" || t.text == "else") {
                fail(std::format("this '{}' does not line up with an 'if'", t.text));
            }
            if (t.text == "except" || t.text == "finally") {
                fail(std::format("this '{}' does not line up with a 'try'", t.text));
            }
        }
        if (isOp("@")) return out.push_back(decorated());
        if (startsMatch()) return out.push_back(matchStatement());
        simpleLine(out);
    }

    // `: NEWLINE INDENT statements DEDENT`, or simple statements on the same line.
    void block(std::vector<Stmt>& body, std::string_view owner, int ownerLine) {
        if (!isOp(":")) {
            if (isOp("=")) fail("use '==' to compare two values; a single '=' assigns a value");
            fail(std::format("expected ':' to finish this '{}' line, but found {}", owner,
                             describe(cur())));
        }
        advance();
        if (cur().type != Tok::Newline) return simpleLine(body);
        advance();
        if (cur().type != Tok::Indent) {
            fail(std::format("expected an indented block after the '{}' on line {}", owner,
                             ownerLine));
        }
        advance();
        while (cur().type != Tok::Dedent) statement(body);
        advance();
    }

    // Reads the header of a clause with `readHeader`, then its block.
    Clause clause(std::size_t first, std::string_view owner, auto readHeader) {
        Clause c;
        c.header.first = at(first).line;
        {
            RecordFacts record(*this, c.facts);
            readHeader(c);
        }
        c.header.last = lastLine_;
        c.text = textOf(first, pos_);
        block(c.body, owner, c.header.first);
        return c;
    }

    // Copies the first clause's header into the statement that owns it.
    static Stmt compound(StmtKind kind, Clause first) {
        Stmt s;
        s.kind = kind;
        s.header = first.header;
        s.text = first.text;
        s.facts = first.facts;
        s.clauses.push_back(std::move(first));
        return s;
    }

    void elseBlock(Stmt& s) {
        if (isWord("else")) {
            s.elseLine = cur().line;
            advance();
            block(s.orelse, "else", s.elseLine);
        }
        s.lastLine = lastLine_;
    }

    Clause conditionClause(std::string_view word) {
        const std::size_t first = pos_;
        advance();
        return clause(first, word,
                      [this](Clause& c) { c.facts.constant = namedExpression().constant; });
    }

    Stmt ifStatement() {
        Stmt s = compound(StmtKind::If, conditionClause("if"));
        while (isWord("elif")) s.clauses.push_back(conditionClause("elif"));
        elseBlock(s);
        return s;
    }

    Stmt whileStatement() {
        ++contexts_.back().loops;
        Stmt s = compound(StmtKind::While, conditionClause("while"));
        --contexts_.back().loops;  // `break` in the else block is not ours
        elseBlock(s);
        return s;
    }

    Stmt forStatement(std::size_t first) {
        advance();
        ++contexts_.back().loops;
        Stmt s = compound(StmtKind::For, clause(first, "for", [this](Clause&) {
            loopTargets();
            starExpressions();
        }));
        --contexts_.back().loops;
        elseBlock(s);
        return s;
    }

    Stmt withStatement(std::size_t first) {
        advance();
        Stmt s = compound(StmtKind::With, clause(first, "with", [this](Clause&) {
            if (!bracketedWithItems()) withItems(":");
        }));
        s.lastLine = lastLine_;
        return s;
    }

    void withItems(std::string_view closer) {
        do {
            if (closer == ")" && isOp(closer)) break;  // after a trailing comma
            expression();
            if (acceptWord("as")) {
                const std::size_t start = pos_;
                requireTarget(binary(1), start);
            }
        } while (acceptOp(","));
    }

    // `with (open(a) as f, open(b) as g):` looks like a tuple until the first
    // `as`. Try the bracketed form, and go back if it does not fit.
    bool bracketedWithItems() {
        if (!isOp("(") || is(at(pos_ + 1), Tok::Op, ")")) return false;
        const std::size_t savedPos = pos_;
        const int savedLine = lastLine_;
        const std::size_t savedCalls = facts_->calls.size();
        try {
            advance();
            withItems(")");
            expectOp(")");
            if (isOp(":")) return true;
        } catch (const SyntaxError&) {
            // Not this form. The ordinary rule reports the error if it is real.
        }
        pos_ = savedPos;
        lastLine_ = savedLine;
        facts_->calls.resize(savedCalls);
        return false;
    }

    Stmt tryStatement() {
        const std::size_t first = pos_;
        const int tryLine = cur().line;
        advance();
        Stmt s = compound(StmtKind::Try,
                          clause(first, "try", [](Clause& c) { c.executable = false; }));
        bool sawPlain = false;
        while (isWord("except")) {
            if (sawPlain) fail("a plain 'except:' must be the last handler");
            const std::size_t start = pos_;
            advance();
            s.clauses.push_back(clause(start, "except", [&](Clause&) {
                if (isOp(":")) {
                    sawPlain = true;
                    return;
                }
                acceptOp("*");
                expression();
                if (isOp(",")) fail("put brackets around several exception types");
                if (acceptWord("as")) expectName("a name after 'as'");
            }));
        }
        const bool sawHandler = s.clauses.size() > 1;
        if (sawHandler) elseBlock(s);
        if (isWord("finally")) {
            const std::size_t start = pos_;
            advance();
            s.clauses.push_back(
                clause(start, "finally", [](Clause& c) { c.executable = false; }));
        } else if (!sawHandler) {
            fail(std::format("the 'try' on line {} needs an 'except' or 'finally' block", tryLine));
        }
        s.lastLine = lastLine_;
        return s;
    }

    Stmt asyncStatement() {
        const std::size_t first = pos_;
        advance();
        if (isWord("def")) return functionDef(first, true);
        if (!isWord("for") && !isWord("with")) unexpected();
        requireAsync(first);
        Stmt s = isWord("for") ? forStatement(first) : withStatement(first);
        s.isAsync = true;
        return s;
    }

    void requireAsync(std::size_t where) const {
        if (!contexts_.back().isAsync) {
            failAt(where, "'async' and 'await' can only be used inside an 'async def'");
        }
    }

    Stmt decorated() {
        const std::size_t first = pos_;
        ExprFacts facts;
        {
            RecordFacts record(*this, facts);
            while (acceptOp("@")) {
                namedExpression();
                if (cur().type != Tok::Newline) unexpected();
                advance();
            }
        }
        Stmt s;
        if (isWord("def")) {
            s = functionDef(first, false);
        } else if (isWord("class")) {
            s = classDef(first);
        } else if (isWord("async") && is(at(pos_ + 1), Tok::Keyword, "def")) {
            advance();
            s = functionDef(first, true);
        } else {
            fail("a decorator must be followed by a function or a class");
        }
        s.facts.calls.insert(s.facts.calls.begin(), facts.calls.begin(), facts.calls.end());
        return s;
    }

    // `first` is the token where the statement starts, which is a decorator if
    // there is one. The current token is `def`.
    Stmt functionDef(std::size_t first, bool isAsync) {
        advance();
        std::string name;
        std::string parameters;
        contexts_.push_back({.kind = Context::Kind::Function, .isAsync = isAsync});
        Stmt s = compound(StmtKind::FunctionDef, clause(first, "def", [&](Clause&) {
            name = expectName("a function name");
            skipTypeParameters();
            expectOp("(");
            const std::size_t start = pos_;
            parameterList(")", true);
            parameters = textOf(start, pos_);
            expectCloser(")");
            if (acceptOp("->")) expression();
        }));
        s.isGenerator = contexts_.back().hasYield;
        contexts_.pop_back();
        s.text = std::format("{}def {}({})", isAsync ? "async " : "", name, parameters);
        s.name = std::move(name);
        s.parameters = std::move(parameters);
        s.isAsync = isAsync;
        s.lastLine = lastLine_;
        return s;
    }

    Stmt classDef(std::size_t first) {
        advance();
        std::string name;
        std::string bases;
        contexts_.push_back({.kind = Context::Kind::Class});
        Stmt s = compound(StmtKind::ClassDef, clause(first, "class", [&](Clause&) {
            name = expectName("a class name");
            skipTypeParameters();
            if (isOp("(")) {
                const std::size_t start = pos_ + 1;
                arguments();
                bases = textOf(start, pos_ - 1);
            }
        }));
        contexts_.pop_back();
        s.text = "class " + name + (bases.empty() ? "" : "(" + bases + ")");
        s.name = std::move(name);
        s.bases = std::move(bases);
        s.lastLine = lastLine_;
        return s;
    }

    void skipTypeParameters() {  // def first[T](items: list[T])
        if (!isOp("[")) return;
        int open = 0;
        do {
            if (isOp("[")) ++open;
            if (isOp("]")) --open;
            if (cur().type == Tok::Newline || cur().type == Tok::End) unexpected();
            advance();
        } while (open > 0);
    }

    void parameterList(std::string_view closer, bool annotated) {
        std::unordered_set<std::string> seen;
        bool sawDefault = false, sawStar = false, sawSlash = false, sawKeywords = false;
        bool bareStar = false;  // a lone `*` that still needs a name after it

        auto parameter = [&](bool starredAnnotation) {
            const std::size_t where = pos_;
            const std::string name = expectName("a parameter name");
            if (!seen.insert(name).second) {
                failAt(where, std::format("the parameter '{}' appears twice", name));
            }
            if (annotated && acceptOp(":")) {
                if (starredAnnotation) starExpression();
                else expression();
            }
        };

        while (!isOp(closer)) {
            if (sawKeywords) fail("nothing can come after the '**' parameter");
            if (isOp("/")) {
                if (sawSlash || sawStar || seen.empty()) unexpected();
                advance();
                sawSlash = true;
            } else if (isOp("*")) {
                if (sawStar) fail("only one '*' is allowed in a parameter list");
                advance();
                sawStar = true;
                bareStar = isOp(",");
                if (!bareStar) parameter(true);
            } else if (acceptOp("**")) {
                if (bareStar) fail("a named parameter must come after the '*'");
                parameter(false);
                sawKeywords = true;
            } else {
                const std::size_t where = pos_;
                parameter(false);
                bareStar = false;
                if (acceptOp("=")) {
                    expression();
                    if (!sawStar) sawDefault = true;
                } else if (sawDefault && !sawStar) {
                    failAt(where, "a parameter without a default cannot follow one with a default");
                }
            }
            if (!acceptOp(",")) break;
        }
        if (bareStar) fail("a named parameter must come after the '*'");
    }

    // `match` is an ordinary name unless the line ends with ':' and a `case`
    // block follows.
    bool startsMatch() const {
        if (!isName("match")) return false;
        std::size_t i = pos_ + 1;
        while (at(i).type != Tok::Newline && at(i).type != Tok::End && at(i).type != Tok::Error) {
            ++i;
        }
        return i > pos_ + 2 && is(at(i - 1), Tok::Op, ":") && at(i + 1).type == Tok::Indent &&
               is(at(i + 2), Tok::Name, "case");
    }

    Stmt matchStatement() {
        const std::size_t first = pos_;
        Stmt s;
        s.kind = StmtKind::Match;
        s.header.first = cur().line;
        advance();
        {
            RecordFacts record(*this, s.facts);
            namedOrStarred();
            while (acceptOp(",") && !isOp(":")) namedOrStarred();
        }
        s.header.last = lastLine_;
        s.text = textOf(first, pos_);
        expectOp(":");
        advance();  // Newline and Indent, both checked by startsMatch()
        advance();
        while (cur().type != Tok::Dedent) {
            if (!isName("case")) fail("expected 'case' inside 'match'");
            const std::size_t start = pos_;
            advance();
            s.clauses.push_back(clause(start, "case", [this](Clause&) { casePattern(); }));
        }
        advance();
        s.lastLine = lastLine_;
        return s;
    }

    // Patterns are not drawn in the diagram, so they are only skipped over.
    void casePattern() {
        if (isOp(":") || isWord("if")) unexpected();
        int open = 0;
        while (open > 0 || !(isOp(":") || isWord("if"))) {
            if (cur().type == Tok::Newline || cur().type == Tok::End) unexpected();
            if (isOp("(") || isOp("[") || isOp("{")) ++open;
            if (isOp(")") || isOp("]") || isOp("}")) --open;
            advance();
        }
        if (acceptWord("if")) namedExpression();
    }

    // One line of simple statements, which `;` may separate.
    void simpleLine(std::vector<Stmt>& out) {
        do {
            const std::size_t first = pos_;
            Stmt s;
            s.header.first = cur().line;
            {
                RecordFacts record(*this, s.facts);
                simple(s);
            }
            s.header.last = s.lastLine = lastLine_;
            s.text = textOf(first, pos_);
            if (s.kind == StmtKind::Simple && pos_ == first + 1 && at(first).type == Tok::String) {
                s.kind = StmtKind::Docstring;
            }
            if (!atStatementEnd()) explainLeftover(first);
            out.push_back(std::move(s));
        } while (acceptOp(";") && cur().type != Tok::Newline);
        if (cur().type != Tok::Newline) unexpected();
        advance();
    }

    [[noreturn]] void explainLeftover(std::size_t first) const {
        if (is(at(first), Tok::Name, "print") && pos_ == first + 1) {
            fail("print needs brackets in Python 3, as in print(\"hello\")");
        }
        unexpected();
    }

    bool atStatementEnd() const { return cur().type == Tok::Newline || isOp(";"); }

    void simple(Stmt& s) {
        const Token& t = cur();
        if (t.type != Tok::Keyword) return expressionStatement();
        const std::string_view word = t.text;
        if (word == "pass") {
            advance();
        } else if (word == "break" || word == "continue") {
            if (contexts_.back().loops == 0) {
                fail(std::format("'{}' can only be used inside a loop", word));
            }
            advance();
            s.kind = word == "break" ? StmtKind::Break : StmtKind::Continue;
        } else if (word == "return") {
            if (contexts_.back().kind != Context::Kind::Function) {
                fail("'return' can only be used inside a function");
            }
            advance();
            s.kind = StmtKind::Return;
            if (!atStatementEnd()) starExpressions();
        } else if (word == "raise") {
            advance();
            s.kind = StmtKind::Raise;
            if (!atStatementEnd()) {
                expression();
                if (acceptWord("from")) expression();
            }
        } else if (word == "assert") {
            advance();
            expression();
            if (acceptOp(",")) expression();
        } else if (word == "del") {
            advance();
            const std::size_t start = pos_;
            requireTarget(starExpressions(), start);
        } else if (word == "global" || word == "nonlocal") {
            if (word == "nonlocal" && contexts_.size() == 1) {
                fail("'nonlocal' can only be used inside a function");
            }
            do {
                advance();  // the word itself, then each comma
                expectName("a variable name");
            } while (isOp(","));
        } else if (word == "import") {
            do {
                advance();
                dottedName();
                if (acceptWord("as")) expectName("a name after 'as'");
            } while (isOp(","));
        } else if (word == "from") {
            advance();
            fromImport();
        } else {
            expressionStatement();
        }
    }

    void dottedName() {
        do expectName("a module name");
        while (acceptOp("."));
    }

    void fromImport() {
        bool relative = false;
        while (acceptOp(".") || acceptOp("...")) relative = true;
        if (!relative || !isWord("import")) dottedName();
        if (!acceptWord("import")) {
            fail(std::format("expected 'import' but found {}", describe(cur())));
        }
        if (isOp("*")) {
            if (contexts_.size() > 1) {
                fail("'import *' is only allowed outside functions and classes");
            }
            return advance();
        }
        const bool brackets = acceptOp("(");
        bool trailingComma = false;
        do {
            if (trailingComma && brackets && isOp(")")) break;
            expectName("a name to import");
            if (acceptWord("as")) expectName("a name after 'as'");
            trailingComma = acceptOp(",");
        } while (trailingComma);
        if (brackets) expectCloser(")");
    }

    void requireTarget(const Value& v, std::size_t start) const {
        if (!v.target || v.starred) {
            failAt(start, "this cannot be given a value; only names, items and attributes can");
        }
    }

    // `a = b = value`, `a += value`, `a: int = value`, or just an expression.
    void expressionStatement() {
        auto value = [this] { return isWord("yield") ? yieldExpression() : starExpressions(); };
        std::size_t start = pos_;
        Value left = value();
        if (isOp(":") && left.single) {
            advance();
            expression();
            if (acceptOp("=")) value();
            return;
        }
        if (isUpdateOperator(cur())) {
            if (!left.single) failAt(start, "this cannot be changed with an update such as '+='");
            advance();
            value();
            return;
        }
        while (isOp("=")) {
            requireTarget(left, start);
            advance();
            start = pos_;
            left = value();
        }
    }

    // ---- expressions, from loosest to tightest binding ----------------------

    static bool isComparison(std::string_view op) {
        return op == "==" || op == "!=" || op == "<" || op == ">" || op == "<=" || op == ">=";
    }

    static bool isUpdateOperator(const Token& t) {  // += -= *= and the others
        return t.type == Tok::Op && t.text.size() >= 2 && t.text.back() == '=' &&
               t.text != ":=" && !isComparison(t.text);
    }

    bool startsExpression() const {
        const Token& t = cur();
        switch (t.type) {
            case Tok::Name:
            case Tok::Number:
            case Tok::String:
            case Tok::FStringStart: return true;
            case Tok::Keyword:
                return t.text == "None" || t.text == "True" || t.text == "False" ||
                       t.text == "not" || t.text == "lambda" || t.text == "await";
            case Tok::Op:
                return t.text == "..." ||
                       (t.text.size() == 1 && std::string_view("([{-+~*").contains(t.text[0]));
            default: return false;
        }
    }

    // Reads the rest of `first, b, c` after the first item.
    Value tupleAfter(const Value& first, auto readItem) {
        Value all{.target = first.target};
        int stars = first.starred ? 1 : 0;
        while (acceptOp(",")) {
            if (!startsExpression()) break;  // a trailing comma
            const Value item = readItem();
            all.target = all.target && item.target;
            stars += item.starred ? 1 : 0;
        }
        if (stars > 1) all.target = false;
        return all;
    }

    Value starExpressions() {
        const std::size_t start = pos_;
        const Value first = starExpression();
        if (isOp(",")) return tupleAfter(first, [this] { return starExpression(); });
        if (first.starred) failAt(start, "a '*' value must be part of a list or tuple");
        return first;
    }

    Value starExpression() {
        if (!acceptOp("*")) return expression();
        return Value{.target = binary(1).target, .starred = true};
    }

    Value namedOrStarred() { return isOp("*") ? starExpression() : namedExpression(); }

    Value namedExpression() {
        if (cur().type == Tok::Name && is(at(pos_ + 1), Tok::Op, ":=")) {
            advance();
            advance();
            expression();
            return {};
        }
        return expression();
    }

    // The part of a loop between `for` and `in`, including the `in`.
    void loopTargets() {
        const std::size_t start = pos_;
        auto item = [this] { return isOp("*") ? starExpression() : binary(1); };
        const Value first = item();
        requireTarget(isOp(",") ? tupleAfter(first, item) : first, start);
        if (!acceptWord("in")) {
            fail(std::format("expected 'in' after the loop variable, but found {}",
                             describe(cur())));
        }
    }

    Value expression() {
        Deeper guard(*this);
        if (isWord("lambda")) return lambda();
        Value v = disjunction();
        if (!acceptWord("if")) return v;
        disjunction();
        if (!acceptWord("else")) {
            fail(std::format("a one-line 'if' needs an 'else', but found {}", describe(cur())));
        }
        expression();
        return {};
    }

    Value lambda() {
        advance();
        parameterList(":", false);
        expectOp(":");
        contexts_.push_back({.kind = Context::Kind::Lambda, .isAsync = contexts_.back().isAsync});
        expression();
        contexts_.pop_back();
        return {};
    }

    Value disjunction() {
        Value v = conjunction();
        while (acceptWord("or")) {
            conjunction();
            v = {};
        }
        return v;
    }

    Value conjunction() {
        Value v = inversion();
        while (acceptWord("and")) {
            inversion();
            v = {};
        }
        return v;
    }

    Value inversion() {
        if (!isWord("not")) return comparison();
        Deeper guard(*this);
        advance();
        inversion();
        return {};
    }

    Value comparison() {
        Value v = binary(1);
        while (acceptComparison()) {
            binary(1);
            v = {};
        }
        return v;
    }

    bool acceptComparison() {
        if (cur().type == Tok::Op && isComparison(cur().text)) {
            advance();
            return true;
        }
        if (acceptWord("in")) return true;
        if (acceptWord("is")) {
            acceptWord("not");
            return true;
        }
        if (isWord("not") && is(at(pos_ + 1), Tok::Keyword, "in")) {
            advance();
            advance();
            return true;
        }
        return false;
    }

    static int precedence(const Token& t) {
        if (t.type != Tok::Op) return 0;
        const std::string_view op = t.text;
        if (op == "|") return 1;
        if (op == "^") return 2;
        if (op == "&") return 3;
        if (op == "<<" || op == ">>") return 4;
        if (op == "+" || op == "-") return 5;
        if (op == "*" || op == "/" || op == "//" || op == "%" || op == "@") return 6;
        return 0;
    }

    // Precedence climbing: reads operators that bind at least as tightly as
    // `lowest`, so one function covers six grammar rules.
    Value binary(int lowest) {
        Value left = unary();
        for (;;) {
            const int p = precedence(cur());
            if (p < lowest) return left;
            advance();
            binary(p + 1);
            left = {};
        }
    }

    Value unary() {
        if (!isOp("-") && !isOp("+") && !isOp("~")) return power();
        Deeper guard(*this);
        advance();
        unary();
        return {};
    }

    Value power() {
        Value v;
        if (isWord("await")) {
            requireAsync(pos_);
            advance();
            primary();
        } else {
            v = primary();
        }
        if (!isOp("**")) return v;
        Deeper guard(*this);
        advance();
        unary();
        return {};
    }

    // An atom followed by any number of `.name`, `(...)` and `[...]`.
    Value primary() {
        Value v = atom();
        for (;;) {
            if (acceptOp(".")) {
                const std::string attribute = expectName("a name after the '.'");
                const std::string owner = v.name.empty() ? "(...)" : v.name;
                v = Value{.target = true, .single = true, .name = owner + "." + attribute};
            } else if (isOp("(")) {
                facts_->calls.push_back(v.name.empty() ? "(...)" : v.name);
                arguments();
                v = {};
            } else if (isOp("[")) {
                subscript();
                v = Value{.target = true, .single = true};
            } else {
                return v;
            }
        }
    }

    void arguments() {
        expectOp("(");
        std::unordered_set<std::string> names;
        bool sawNamed = false, sawDoubleStar = false;
        for (int count = 0; !isOp(")"); ++count) {
            const std::size_t start = pos_;
            if (acceptOp("**")) {
                expression();
                sawDoubleStar = true;
            } else if (acceptOp("*")) {
                if (sawDoubleStar) failAt(start, "a '*' argument cannot follow a '**' argument");
                expression();
            } else if (cur().type == Tok::Name && is(at(pos_ + 1), Tok::Op, "=")) {
                if (!names.emplace(cur().text).second) {
                    fail(std::format("the argument '{}' is given twice", cur().text));
                }
                advance();
                advance();
                expression();
                sawNamed = true;
            } else {
                namedExpression();
                if (startsComprehension()) {
                    comprehension(true);
                    if (count > 0 || !isOp(")")) {
                        failAt(start, "put brackets around this inline loop");
                    }
                } else if (isOp("=")) {
                    failAt(start, "use '==' to compare two values; a single '=' assigns a value");
                } else if (sawNamed || sawDoubleStar) {
                    failAt(start, "a plain argument cannot come after a named one");
                }
            }
            if (!acceptOp(",")) break;
        }
        expectCloser(")");
    }

    void subscript() {
        expectOp("[");
        auto sliceEnds = [this] { return isOp(":") || isOp(",") || isOp("]"); };
        do {
            if (isOp("*")) {
                starExpression();
                continue;
            }
            if (!isOp(":")) namedExpression();
            if (acceptOp(":")) {
                if (!sliceEnds()) expression();
                if (acceptOp(":") && !sliceEnds()) expression();
            }
        } while (acceptOp(",") && !isOp("]"));
        expectCloser("]");
    }

    bool startsComprehension() const {
        return isWord("for") || (isWord("async") && is(at(pos_ + 1), Tok::Keyword, "for"));
    }

    // `for x in items if test`, the inline loop of a list, set or generator.
    void comprehension(bool generator) {
        while (startsComprehension()) {
            if (isWord("async")) {
                if (!generator) requireAsync(pos_);
                advance();
            }
            advance();
            loopTargets();
            disjunction();
            while (acceptWord("if")) disjunction();
        }
    }

    Value yieldExpression() {
        Context& context = contexts_.back();
        if (context.kind == Context::Kind::Module || context.kind == Context::Kind::Class) {
            fail("'yield' can only be used inside a function");
        }
        context.hasYield = true;
        advance();
        if (isWord("from")) {
            if (context.isAsync) fail("'yield from' cannot be used inside an 'async def'");
            advance();
            expression();
        } else if (startsExpression()) {
            starExpressions();
        }
        return {};
    }

    Value atom() {
        const Token& t = cur();
        switch (t.type) {
            case Tok::Name:
                advance();
                return Value{.target = true, .single = true, .name = std::string(t.text)};
            case Tok::Number: {
                advance();
                Value v;
                if (t.text.find_first_not_of("0123456789_") == std::string_view::npos) {
                    v.constant = t.text.find_first_not_of("0_") != std::string_view::npos;
                }
                return v;
            }
            case Tok::String:
            case Tok::FStringStart: return strings();
            case Tok::Keyword:
                if (t.text == "True" || t.text == "False" || t.text == "None") {
                    advance();
                    return Value{.constant = t.text == "True"};
                }
                break;
            case Tok::Op:
                if (t.text == "(") return bracketed();
                if (t.text == "[") return list();
                if (t.text == "{") return dictOrSet();
                if (acceptOp("...")) return {};
                break;
            default: break;
        }
        unexpected();
    }

    Value bracketed() {
        advance();
        if (acceptOp(")")) return Value{.target = true};
        if (isWord("yield")) {
            yieldExpression();
            expectCloser(")");
            return {};
        }
        const std::size_t start = pos_;
        Value v = namedOrStarred();
        if (startsComprehension()) {
            if (v.starred) failAt(start, "'*' cannot be used in an inline loop");
            comprehension(true);
            v = {};
        } else if (isOp(",")) {
            v = tupleAfter(v, [this] { return namedOrStarred(); });
        } else if (v.starred) {
            failAt(start, "a '*' value must be part of a list or tuple");
        }
        expectCloser(")");
        return v;
    }

    Value list() {
        advance();
        if (acceptOp("]")) return Value{.target = true, .name = "list"};
        const std::size_t start = pos_;
        Value v = namedOrStarred();
        if (startsComprehension()) {
            if (v.starred) failAt(start, "'*' cannot be used in an inline loop");
            comprehension(false);
            v = {};
        } else {
            v = tupleAfter(v, [this] { return namedOrStarred(); });
        }
        expectCloser("]");
        v.name = "list";
        return v;
    }

    Value dictOrSet() {
        advance();
        const Value result{.name = "dict"};
        bool isDict = false;
        for (int count = 0; !isOp("}"); ++count) {
            const std::size_t start = pos_;
            bool unpack = false;
            bool pair = false;
            if (acceptOp("**")) {
                binary(1);
                unpack = pair = true;
            } else {
                unpack = namedOrStarred().starred;
                if (!unpack && acceptOp(":")) {
                    expression();
                    pair = true;
                }
            }
            if (count == 0) isDict = pair;
            if (isDict != pair) failAt(start, "this mixes 'key: value' pairs with single values");
            if (count == 0 && startsComprehension()) {
                if (unpack) failAt(start, "'*' cannot be used in an inline loop");
                comprehension(false);
                break;
            }
            if (!acceptOp(",")) break;
        }
        expectCloser("}");
        return result;
    }

    // One or more string literals side by side, which Python joins together.
    Value strings() {
        std::optional<bool> bytes;
        while (cur().type == Tok::String || cur().type == Tok::FStringStart) {
            const Token& t = cur();
            const std::string_view prefix = t.text.substr(0, t.text.find_first_of("'\""));
            const bool isBytes = prefix.find_first_of("bB") != std::string_view::npos;
            if (bytes.value_or(isBytes) != isBytes) fail("text and bytes strings cannot be joined");
            bytes = isBytes;
            if (isBytes && std::ranges::any_of(t.text, [](unsigned char c) { return c >= 0x80; })) {
                fail("a bytes string can only hold plain ASCII characters");
            }
            advance();
            if (t.type == Tok::FStringStart) {
                while (cur().type == Tok::FieldOpen) formatField();
                if (cur().type != Tok::FStringEnd) unexpected();
                advance();
            }
        }
        return Value{.name = "str"};
    }

    void formatField() {  // {value=!r:>10}
        Deeper guard(*this);
        advance();
        if (cur().type == Tok::FieldClose) fail("f-string: something must go between '{' and '}'");
        if (isWord("yield")) yieldExpression();
        else starExpressions();
        acceptOp("=");
        if (cur().type == Tok::FieldConvert) {
            advance();
            if (!isName("r") && !isName("s") && !isName("a")) {
                fail("f-string: '!' must be followed by r, s or a");
            }
            advance();
        }
        if (cur().type == Tok::FieldSpec) {
            advance();
            while (cur().type == Tok::FieldOpen) formatField();
        }
        if (cur().type != Tok::FieldClose) unexpected();
        advance();
    }

    Program program_;
    LexResult lex_;
    std::size_t pos_ = 0;
    int lastLine_ = 1;  // last line of the most recent real token
    int depth_ = 0;
    ExprFacts* facts_ = nullptr;
    std::vector<Context> contexts_;  // stack of enclosing functions and classes
};

} // namespace

Program parseProgram(std::string_view source) { return Parser(source).run(); }

} // namespace ce
