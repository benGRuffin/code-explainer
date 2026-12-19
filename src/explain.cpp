#include "explain.hpp"

#include "lexer.hpp"
#include "text.hpp"

#include <algorithm>
#include <format>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ce {
namespace {

constexpr std::size_t kMaxSnippet = 60;

// ---- looking inside a statement ----
//
// The syntax tree keeps each statement as text, so the rules split it into tokens
// again. "Top level" means outside all brackets: in `f(a, b), c` only the second
// comma is at the top level.

struct Code {
    std::string_view source;         // what the token positions refer to
    std::span<const Token> tokens;

    bool empty() const { return tokens.empty(); }
    std::size_t size() const { return tokens.size(); }
    const Token& operator[](std::size_t i) const { return tokens[i]; }
    Code part(std::size_t first, std::size_t last) const {
        return {source, tokens.subspan(first, last - first)};
    }
    Code after(std::size_t first) const { return part(first, size()); }
    std::string_view text() const {
        if (empty()) return {};
        return source.substr(tokens.front().begin, tokens.back().end - tokens.front().begin);
    }
    bool is(std::string_view word) const { return size() == 1 && tokens[0].text == word; }
};

bool opens(const Token& t) {
    return t.type == Tok::FStringStart || t.type == Tok::FieldOpen ||
           (t.type == Tok::Op && (t.text == "(" || t.text == "[" || t.text == "{"));
}

bool closes(const Token& t) {
    return t.type == Tok::FStringEnd || t.type == Tok::FieldClose ||
           (t.type == Tok::Op && (t.text == ")" || t.text == "]" || t.text == "}"));
}

using TokenTest = std::function<bool(const Token&)>;

// The first top-level token that passes `test`, if any. A lambda's own commas,
// colons and equals signs are not searched.
std::optional<std::size_t> find(const Code& code, const TokenTest& test) {
    int depth = 0;
    for (std::size_t i = 0; i < code.size(); ++i) {
        const Token& t = code[i];
        if (closes(t)) --depth;
        if (depth == 0 && test(t)) return i;
        if (depth == 0 && t.type == Tok::Keyword && t.text == "lambda") return std::nullopt;
        if (opens(t)) ++depth;
    }
    return std::nullopt;
}

std::optional<std::size_t> find(const Code& code, Tok type, std::string_view text) {
    return find(code, [=](const Token& t) { return t.type == type && t.text == text; });
}

std::vector<Code> split(Code code, std::string_view op) {
    std::vector<Code> parts;
    while (const auto at = find(code, Tok::Op, op)) {
        parts.push_back(code.part(0, *at));
        code = code.after(*at + 1);
    }
    if (!code.empty() || parts.empty()) parts.push_back(code);
    return parts;
}

// The inside of `code` when one pair of brackets holds all of it.
std::optional<Code> insideBrackets(const Code& code, std::string_view open) {
    if (code.size() < 2 || code[0].type != Tok::Op || code[0].text != open) return std::nullopt;
    int depth = 0;
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (opens(code[i])) ++depth;
        if (closes(code[i]) && --depth == 0) {
            if (i + 1 != code.size()) return std::nullopt;
            return code.part(1, i);
        }
    }
    return std::nullopt;
}

struct Call {
    std::string name;  // dotted, as in "numbers.append"
    Code arguments;
};

// `name(...)` or `a.b.name(...)`, with nothing after the closing bracket.
std::optional<Call> asCall(const Code& code) {
    std::size_t i = 0;
    std::string name;
    while (i < code.size() && code[i].type == Tok::Name) {
        name += code[i++].text;
        if (i >= code.size() || code[i].text != ".") break;
        name += '.';
        ++i;
    }
    if (name.empty() || name.back() == '.') return std::nullopt;
    const auto arguments = insideBrackets(code.after(i), "(");
    if (!arguments) return std::nullopt;
    return Call{name, *arguments};
}

// Is the variable `name` used in `code`? `x.name` and `f(name=1)` do not count.
bool mentions(const Code& code, std::string_view name) {
    for (std::size_t i = 0; i < code.size(); ++i) {
        if (code[i].type != Tok::Name || code[i].text != name) continue;
        const bool attribute = i > 0 && code[i - 1].text == ".";
        const bool argumentName = i + 1 < code.size() && code[i + 1].text == "=";
        if (!attribute && !argumentName) return true;
    }
    return false;
}

// ---- wording ----

std::string quote(std::string_view code) {
    // A backtick inside the code would end the quote early.
    if (code.contains('`')) return "the code here";
    return "`" + clip(code, kMaxSnippet) + "`";
}
std::string quote(const Code& code) { return quote(code.text()); }

// "a", "a and b", "a, b and c"
std::string listOf(const std::vector<std::string>& items) {
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) out += i + 1 == items.size() ? " and " : ", ";
        out += items[i];
    }
    return out;
}

std::string count(std::size_t n, std::string_view one, std::string_view many) {
    return std::format("{} {}", n, n == 1 ? one : many);
}

// Turns a test into the words after "Asks a yes-or-no question:".
std::string questionFor(const Code& test) {
    static const std::unordered_map<std::string_view, std::string_view> words{
        {"==", "equal to"}, {"!=", "different from"}, {">", "more than"},
        {"<", "less than"}, {">=", "at least"},       {"<=", "at most"},
        {"in", "in"},       {"not in", "missing from"}, {"is", "the same as"},
        {"is not", "something other than"},
    };
    std::vector<std::pair<std::size_t, std::size_t>> comparisons;  // token ranges
    bool simple = true;
    int depth = 0;
    for (std::size_t i = 0; i < test.size(); ++i) {
        if (closes(test[i])) --depth;
        if (depth == 0 && (test[i].type == Tok::Op || test[i].type == Tok::Keyword)) {
            const std::string_view t = test[i].text;
            const bool second = i + 1 < test.size() && ((t == "not" && test[i + 1].text == "in") ||
                                                        (t == "is" && test[i + 1].text == "not"));
            if (second) {
                comparisons.emplace_back(i, i + 2);
                ++i;
                continue;
            }
            if (words.contains(t)) comparisons.emplace_back(i, i + 1);
            if (t == "and" || t == "or" || t == "not" || t == "if" || t == "lambda" || t == ":=") {
                simple = false;
            }
        }
        if (opens(test[i])) ++depth;
    }
    if (simple && comparisons.size() == 1) {
        const auto [first, last] = comparisons[0];
        const std::string op = last - first == 1
                                   ? std::string(test[first].text)
                                   : std::format("{} {}", test[first].text, test[first + 1].text);
        return std::format("is {} {} {}?", quote(test.part(0, first)), words.at(op),
                           quote(test.after(last)));
    }
    return std::format("is {} true?", quote(test));
}

// ---- the rules ----

class LineExplainer {
public:
    explicit LineExplainer(const Program& program) {
        collectNames(program.body, false);
        block(program.body);
    }

    std::map<int, Explanation> take() { return std::move(lines_); }

private:
    struct Definition {
        int line = 0;
        bool isClass = false;
    };

    struct Function {
        std::string name;
        std::string className;  // empty unless it is a method
    };

    // Finds the functions and classes that the program makes, so a call to one can
    // say where it is. A name that is made twice is left out, because the rules
    // cannot tell which one a call means.
    void collectNames(const std::vector<Stmt>& body, bool inClass) {
        for (const Stmt& s : body) {
            const bool isClass = s.kind == StmtKind::ClassDef;
            if (isClass || (s.kind == StmtKind::FunctionDef && !inClass)) {
                const bool isNew = definitions_.emplace(s.name, Definition{s.header.first, isClass}).second;
                if (!isNew) definitions_[s.name].line = 0;
            }
            for (const Clause& c : s.clauses) collectNames(c.body, isClass);
            collectNames(s.orelse, false);
        }
    }

    const Definition* definitionOf(const std::string& name) const {
        const auto found = definitions_.find(name);
        return found == definitions_.end() || found->second.line == 0 ? nullptr : &found->second;
    }

    void add(int line, Explanation e) {
        Explanation& old = lines_[line];
        old.beginner += (old.beginner.empty() ? "" : " ") + e.beginner;
        old.technical += (old.technical.empty() ? "" : " ") + e.technical;
    }

    void block(const std::vector<Stmt>& body) {
        for (const Stmt& s : body) statement(s);
    }

    void statement(const Stmt& s) {
        const std::vector<Token> tokens = tokenize(s.text).tokens;
        const Code code{s.text, withoutEnd(tokens)};
        const int line = s.header.first;
        switch (s.kind) {
            case StmtKind::Docstring: return;
            case StmtKind::If: return ifStatement(s);
            case StmtKind::While:
                add(line, whileLine(s, code.after(1)));
                return loopBody(s);
            case StmtKind::For:
                add(line, forLine(s, code));
                return loopBody(s);
            case StmtKind::With:
                add(line, withLine(code));
                return block(s.clauses[0].body);
            case StmtKind::FunctionDef: return functionDef(s);
            case StmtKind::ClassDef: return classDef(s);
            case StmtKind::Try: return tryStatement(s);
            case StmtKind::Match: return matchStatement(s, code);
            case StmtKind::Return: return add(line, returnLine(s, code));
            case StmtKind::Raise: return add(line, raiseLine(code));
            case StmtKind::Break:
                return add(line, {std::format("Leaves the loop that starts on line {}, right away.",
                                              loops_.back()),
                                  std::format("Exits the loop on line {}.", loops_.back())});
            case StmtKind::Continue:
                return add(line, {std::format("Skips the rest of this round and goes back to the "
                                              "loop on line {}.", loops_.back()),
                                  std::format("Jumps to the loop header on line {}.", loops_.back())});
            case StmtKind::Simple: {
                Explanation e = simple(code);
                noteRecursion(s.facts, e);
                return add(line, std::move(e));
            }
        }
    }

    static std::span<const Token> withoutEnd(const std::vector<Token>& tokens) {
        std::size_t n = tokens.size();
        while (n > 0 && (tokens[n - 1].type == Tok::End || tokens[n - 1].type == Tok::Newline ||
                         tokens[n - 1].type == Tok::Error)) {
            --n;
        }
        return {tokens.data(), n};
    }

    // ---- tests and loops ----

    // Says what runs when a test is true, which may be on the same line.
    static std::string whatRuns(const Clause& c) {
        const bool sameLine = !c.body.empty() && c.body.front().header.first == c.header.last;
        return sameLine ? "the rest of this line runs" : "the indented lines below run";
    }

    void ifStatement(const Stmt& s) {
        for (std::size_t i = 0; i < s.clauses.size(); ++i) {
            const Clause& c = s.clauses[i];
            const std::vector<Token> tokens = tokenize(c.text).tokens;
            const Code test = Code{c.text, withoutEnd(tokens)}.after(1);

            std::string otherwise = "they are skipped";
            std::string target = "control moves past the block";
            if (i + 1 < s.clauses.size()) {
                const int next = s.clauses[i + 1].header.first;
                otherwise = std::format("the question on line {} comes next", next);
                target = std::format("control moves to the `elif` on line {}", next);
            } else if (s.elseLine > 0) {
                otherwise = "the part under `else` runs";
                target = std::format("control moves to the `else` on line {}", s.elseLine);
            } else if (whatRuns(c).starts_with("the rest")) {
                otherwise = "it is skipped";
            }

            Explanation e;
            if (i > 0) {
                e.beginner = "Reached only if every answer above was no. ";
                e.technical = "Evaluated only when the tests above are false. ";
            }
            if (c.facts.constant.has_value()) {
                const bool always = *c.facts.constant;
                e.beginner += always ? std::format("This test is always true, so {}.", whatRuns(c))
                                     : "This test is never true, so what it controls never runs.";
                e.technical += std::format("Constant condition: the block {} runs.",
                                           always ? "always" : "never");
            } else {
                e.beginner += std::format("Asks a yes-or-no question: {} If yes, {}. If no, {}.",
                                          questionFor(test), whatRuns(c), otherwise);
                e.technical += std::format("Tests {}. If false, {}.", quote(test), target);
            }
            add(c.header.first, std::move(e));
            block(c.body);
        }
        block(s.orelse);
    }

    static Explanation whileLine(const Stmt& s, const Code& test) {
        Explanation e;
        if (s.facts.constant == true) {
            e = {"Starts a loop that repeats forever, unless something inside it leaves the loop.",
                 "Infinite loop. Only `break`, `return` or an exception ends it."};
        } else if (s.facts.constant == false) {
            e = {"This test is never true, so this loop never runs.",
                 "Constant condition: the body never runs."};
        } else {
            e = {std::format("Starts a loop. Before each round it asks: {} As long as the answer is "
                             "yes, {} again.", questionFor(test), whatRuns(s.clauses[0])),
                 std::format("Tests {} before each pass, and exits when it is false.", quote(test))};
        }
        return withLoopElse(s, std::move(e));
    }

    static Explanation withLoopElse(const Stmt& s, Explanation e) {
        if (s.elseLine > 0) {
            e.beginner += " If the loop ends without a `break`, the part under `else` runs.";
            e.technical += std::format(" The `else` on line {} runs unless `break` ends the loop.",
                                       s.elseLine);
        }
        return e;
    }

    Explanation forLine(const Stmt& s, Code code) const {
        while (!code.empty() && code[0].text != "for") code = code.after(1);  // skips `async`
        const auto in = find(code, Tok::Keyword, "in");
        if (!in) return {"Starts a loop.", "Starts a loop."};
        const Code target = code.part(1, *in);
        const Code items = code.after(*in + 1);
        const std::vector<Code> names = split(target, ",");
        const std::string each = quote(target);
        const auto call = asCall(items);
        const bool builtIn = call && !definitionOf(call->name);
        const std::vector<Code> arguments = call ? split(call->arguments, ",") : std::vector<Code>{};
        const bool plain = std::ranges::none_of(arguments, [](const Code& a) {
            return a.empty() || a[0].text.starts_with('*') || find(a, Tok::Op, "=").has_value();
        });

        Explanation e{
            std::format("Starts a loop that goes through {} one item at a time. Each time, {}",
                        quote(items), names.size() > 1
                                          ? std::format("{} hold the parts of the next item.", each)
                                          : std::format("{} is the current item.", each)),
            std::format("Iterates over {}, binding {} on each pass.", quote(items), each)};

        if (builtIn && plain && call->name == "range") {
            e.technical = std::format("Iterates {} over {}. The stop value is not included.", each,
                                      quote(items));
            if (arguments.size() == 1) {
                e.beginner = std::format("Starts a loop. {} counts up from `0` and stops before {}.",
                                         each, quote(arguments[0]));
            } else if (arguments.size() == 2) {
                e.beginner = std::format("Starts a loop. {} counts up from {} and stops before {}.",
                                         each, quote(arguments[0]), quote(arguments[1]));
            } else {
                e.beginner = std::format("Starts a loop. {} starts at {} and changes by {} each time. "
                                         "It stops before {}.", each, quote(arguments[0]),
                                         quote(arguments[2]), quote(arguments[1]));
            }
        } else if (builtIn && plain && call->name == "enumerate" && arguments.size() == 1 &&
                   names.size() == 2) {
            e.beginner = std::format("Starts a loop that goes through {} one item at a time. Each "
                                     "time, {} is the position, counted from 0, and {} is the item.",
                                     quote(arguments[0]), quote(names[0]), quote(names[1]));
        } else if (call && call->name.ends_with(".items") && call->arguments.empty() &&
                   names.size() == 2) {
            e.beginner = std::format("Starts a loop that goes through the pairs in {}. Each time, {} "
                                     "is the key and {} is its value.",
                                     quote(std::string_view(call->name).substr(0, call->name.size() - 6)),
                                     quote(names[0]), quote(names[1]));
        }
        return withLoopElse(s, std::move(e));
    }

    void loopBody(const Stmt& s) {
        loops_.push_back(s.header.first);
        block(s.clauses[0].body);
        loops_.pop_back();
        block(s.orelse);
    }

    // ---- functions and classes ----

    void functionDef(const Stmt& s) {
        std::vector<std::string> names;
        const std::vector<Token> tokens = tokenize(s.parameters).tokens;
        for (const Code& p : split({s.parameters, withoutEnd(tokens)}, ",")) {
            for (const Token& t : p.tokens) {  // skips the stars in *args and **options
                if (t.type != Tok::Name) continue;
                names.push_back(quote(t.text));
                break;
            }
        }
        const bool method = !className_.empty();
        if (method && !names.empty() && (names[0] == "`self`" || names[0] == "`cls`")) {
            names.erase(names.begin());
        }
        const std::string given =
            names.empty() ? "" : std::format(" It is given {}.", listOf(names));

        Explanation e;
        if (method && s.name == "__init__") {
            e.beginner = std::format("Runs by itself each time a new {} is made, to set it up.{}",
                                     quote(className_), given);
        } else if (method) {
            e.beginner = std::format("Makes a function called {} that belongs to {}.{}", quote(s.name),
                                     quote(className_), given);
        } else {
            e.beginner = std::format("Makes a function called {}, to use later.{}", quote(s.name), given);
        }
        if (s.isGenerator) e.beginner += " It hands back its values one at a time.";
        e.technical = std::format("Defines the {}{} {}. The body runs when it is called, not here.",
                                  s.isAsync ? "async " : "",
                                  s.isGenerator ? "generator" : method ? "method" : "function",
                                  quote(std::format("{}({})", s.name, s.parameters)));
        add(s.header.first, std::move(e));

        functions_.push_back({s.name, className_});
        const std::string savedClass = std::exchange(className_, "");
        const std::vector<int> savedLoops = std::exchange(loops_, {});
        block(s.clauses[0].body);
        loops_ = savedLoops;
        className_ = savedClass;
        functions_.pop_back();
    }

    void classDef(const Stmt& s) {
        const std::string base =
            s.bases.empty() ? "" : std::format(" It builds on {}.", quote(s.bases));
        add(s.header.first,
            {std::format("Makes a class called {}. A class is a plan for objects that keep their own "
                         "values and have their own functions.{}", quote(s.name), base),
             std::format("Defines the class {}. Its body runs now, and its methods run when they are "
                         "called.", quote(s.text.substr(6)))});
        const std::string savedClass = std::exchange(className_, s.name);
        const std::vector<int> savedLoops = std::exchange(loops_, {});
        block(s.clauses[0].body);
        loops_ = savedLoops;
        className_ = savedClass;
    }

    Explanation returnLine(const Stmt& s, const Code& code) const {
        const Code value = code.after(1);
        Explanation e{"Ends the function here.", "Returns `None`."};
        if (!value.empty()) {
            e = {std::format("Ends the function and gives back {}.", quote(value)),
                 std::format("Returns {} to the caller.", quote(value))};
        }
        noteRecursion(s.facts, e);
        return e;
    }

    // Adds a note when a statement calls the function that it is part of.
    void noteRecursion(const ExprFacts& facts, Explanation& e) const {
        if (functions_.empty()) return;
        const Function& f = functions_.back();
        const bool calls = std::ranges::any_of(facts.calls, [&](const std::string& call) {
            if (f.className.empty()) return call == f.name;
            return call == "self." + f.name || call == "cls." + f.name ||
                   call == f.className + "." + f.name;
        });
        if (!calls) return;
        e.beginner += " To do that, the function calls itself, which is called recursion.";
        e.technical += " This is a recursive call.";
    }

    // ---- blocks that the flowchart draws as one box ----

    static Explanation raiseLine(const Code& code) {
        const Code error = code.after(1);
        if (error.empty()) {
            return {"Passes on the error that is being handled.", "Re-raises the current exception."};
        }
        return {std::format("Stops here with an error: {}.", quote(error)),
                std::format("Raises {}.", quote(error))};
    }

    void tryStatement(const Stmt& s) {
        for (const Clause& c : s.clauses) {
            if (c.executable) exceptLine(c);  // `try:` and `finally:` have no line of their own
            block(c.body);
        }
        block(s.orelse);
    }

    void exceptLine(const Clause& c) {
        const std::vector<Token> tokens = tokenize(c.text).tokens;
        Code error = Code{c.text, withoutEnd(tokens)}.after(1);
        if (!error.empty() && error[0].text == "*") error = error.after(1);
        std::string name;
        if (const auto as = find(error, Tok::Keyword, "as")) {
            name = quote(error.after(*as + 1));
            error = error.part(0, *as);
        }
        const std::string kind = error.empty() ? "any error" : quote(error);
        Explanation e{
            std::format("Runs only if the `try` part above fails with {}.{}", kind,
                        name.empty() ? "" : std::format(" The error is then called {}.", name)),
            std::format("Handles {} from the `try` block{}.",
                        error.empty() ? "every exception" : quote(error),
                        name.empty() ? "" : ", bound to " + name)};
        add(c.header.first, std::move(e));
    }

    void matchStatement(const Stmt& s, const Code& code) {
        const std::string subject = quote(code.after(1));
        add(s.header.first,
            {std::format("Compares {} with each `case` below, and runs the first one that fits.", subject),
             std::format("Matches {} against the patterns below, in order.", subject)});
        for (const Clause& c : s.clauses) {
            const std::vector<Token> tokens = tokenize(c.text).tokens;
            const Code pattern = Code{c.text, withoutEnd(tokens)}.after(1);
            if (pattern.is("_")) {
                add(c.header.first, {"Runs if nothing above fits.", "The wildcard: matches anything."});
            } else {
                add(c.header.first, {std::format("Runs if the value fits {}.", quote(pattern)),
                                     std::format("Matches the pattern {}.", quote(pattern))});
            }
            block(c.body);
        }
    }

    static Explanation withLine(Code code) {
        while (!code.empty() && code[0].text != "with") code = code.after(1);  // skips `async`
        Code item = code.after(1);
        const std::string all = quote(item);
        if (const auto as = find(item, Tok::Keyword, "as")) {
            const Code name = item.after(*as + 1);
            const auto call = asCall(item.part(0, *as));
            if (call && call->name == "open" && !find(name, Tok::Op, ",")) {
                return {std::format("Opens a file and calls it {} in the indented lines below. The "
                                    "file is closed afterwards, even if there is an error.", quote(name)),
                        std::format("Enters the context manager {}. The file is closed on exit, also "
                                    "after an exception.", all)};
            }
        }
        return {std::format("Sets up {} for the indented lines below, and cleans up afterwards, even "
                            "if there is an error.", all),
                std::format("Enters the context manager {}. Its exit step always runs.", all)};
    }

    // ---- simple statements ----

    Explanation simple(const Code& code) const {
        if (code.empty()) return {"Runs this line.", "Runs this statement."};
        const Token& first = code[0];
        if (first.type == Tok::Keyword) {
            const Code rest = code.after(1);
            if (first.text == "pass") {
                return {"Does nothing. Python needs a line here, so this fills the space.",
                        "Placeholder with no effect."};
            }
            if (first.text == "import" || first.text == "from") return importLine(code);
            if (first.text == "assert") return assertLine(rest);
            if (first.text == "del") {
                return {std::format("Removes {}.", quote(rest)), std::format("Deletes {}.", quote(rest))};
            }
            if (first.text == "global" || first.text == "nonlocal") {
                return {std::format("Says that {} here means the one from outside this function.",
                                    quote(rest)),
                        std::format("Makes {} refer to the {} variable.", quote(rest),
                                    first.text == "global" ? "module's" : "enclosing function's")};
            }
        }
        // A type note: `age: int = 5`, or `age: int` with no value yet.
        if (const auto colon = find(code, Tok::Op, ":")) {
            const Code target = code.part(0, *colon);
            Code type = code.after(*colon + 1);
            const auto equals = find(type, Tok::Op, "=");
            if (!equals) {
                return {std::format("Notes that {} is meant to hold {}. It does not store anything yet.",
                                    quote(target), quote(type)),
                        std::format("Annotates {} as {} without binding it.", quote(target), quote(type))};
            }
            Explanation e = assignment({target}, type.after(*equals + 1));
            type = type.part(0, *equals);
            e.beginner += std::format(" {} is a note about the kind of value.", quote(type));
            e.technical += std::format(" Annotated as {}.", quote(type));
            return e;
        }
        if (const auto update = find(code, isUpdate)) {
            return updateLine(code.part(0, *update), code[*update].text, code.after(*update + 1));
        }
        std::vector<Code> parts = split(code, "=");
        if (parts.size() > 1) {
            const Code value = parts.back();
            parts.pop_back();
            return assignment(parts, value);
        }
        return expression(code);
    }

    static bool isUpdate(const Token& t) {  // += -= *= and the others
        return t.type == Tok::Op && t.text.size() >= 2 && t.text.back() == '=' && t.text != "==" &&
               t.text != "!=" && t.text != "<=" && t.text != ">=" && t.text != ":=";
    }

    static Explanation importLine(const Code& code) {
        if (code[0].text == "from") {
            if (const auto import = find(code, Tok::Keyword, "import")) {
                const std::string module = quote(code.part(1, *import));
                Code names = code.after(*import + 1);
                if (const auto inside = insideBrackets(names, "(")) names = *inside;
                if (names.is("*")) {
                    return {std::format("Brings in everything from {}, to use below.", module),
                            std::format("Imports every public name from {}.", module)};
                }
                return {std::format("Brings in {} from {}, to use below.", quote(names), module),
                        std::format("Imports {} from {}.", quote(names), module)};
            }
        }
        return {std::format("Brings in {}, so the lines below can use it.", quote(code.after(1))),
                std::format("Imports {}.", quote(code.after(1)))};
    }

    static Explanation assertLine(const Code& rest) {
        const Code test = split(rest, ",").front();
        return {std::format("Makes sure of something: {} If not, the program stops with an error.",
                            questionFor(test)),
                std::format("Raises AssertionError if {} is false.", quote(test))};
    }

    static Explanation updateLine(const Code& target, std::string_view op, const Code& value) {
        const std::string t = quote(target);
        const std::string v = quote(value);
        std::string plain = std::format("Changes {} using {}.", t, v);
        if (op == "+=") plain = std::format("Adds {} to {}.", v, t);
        if (op == "-=") plain = std::format("Takes {} away from {}.", v, t);
        if (op == "*=") plain = std::format("Multiplies {} by {}.", t, v);
        if (op == "/=") plain = std::format("Divides {} by {}.", t, v);
        if (op == "//=") plain = std::format("Divides {} by {} and rounds down.", t, v);
        if (op == "%=") plain = std::format("Replaces {} with what is left after dividing it by {}.", t, v);
        if (op == "**=") plain = std::format("Raises {} to the power {}.", t, v);
        return {plain, std::format("Updates {} with `{}` and {}.", t, op, v)};
    }

    Explanation assignment(const std::vector<Code>& targets, const Code& value) const {
        const std::string v = quote(value);
        if (targets.size() > 1) {
            std::vector<std::string> names;
            for (const Code& t : targets) names.push_back(quote(t));
            return {std::format("Works out {} and stores it in {}.", v, listOf(names)),
                    std::format("Binds {} to the same object, {}.", listOf(names), v)};
        }
        const Code& target = targets[0];
        const std::string t = quote(target);
        if (find(target, Tok::Op, ",") || target[0].text == "(" || target[0].text == "[") {
            return {std::format("Works out {} and puts the parts into {}, in that order.", v, t),
                    std::format("Unpacks {} into {}. The right side is worked out first.", v, t)};
        }
        if (target.size() > 1) {  // numbers[0] or self.name
            const bool item = target[target.size() - 1].text == "]";
            return {std::format("Stores {} in {}{}.", v, t, item ? ", one place inside a larger value" : ""),
                    std::format("Sets the {} {} to {}.", item ? "item" : "attribute", t, v)};
        }
        if (const auto made = literal(t, value)) return *made;
        if (mentions(value, target.text())) {
            return {std::format("Works out {} and stores the result back in {}.", v, t),
                    std::format("Rebinds {} to {}, using its old value.", t, v)};
        }
        if (value.size() == 1 && value[0].type == Tok::Name) {
            return {std::format("Gives {} the same value as {}.", t, v),
                    std::format("Binds {} to the object that {} refers to.", t, v)};
        }
        if (value[0].type == Tok::Keyword && value[0].text == "lambda") {
            return {std::format("Makes a small function and calls it {}.", t),
                    std::format("Binds {} to {}.", t, v)};
        }
        if (const auto call = asCall(value)) {
            if (const auto e = storedCall(t, *call)) return *e;
        }
        return {std::format("Works out {} and stores the result in {}.", v, t),
                std::format("Binds {} to {}.", t, v)};
    }

    // A value that is written out in the code: 0, "text", [1, 2], {} and so on.
    static std::optional<Explanation> literal(const std::string& t, const Code& value) {
        const std::string v = quote(value);
        const bool negative = value.size() == 2 && value[0].text == "-" && value[1].type == Tok::Number;
        if (negative || (value.size() == 1 && value[0].type == Tok::Number) || value.is("True") ||
            value.is("False")) {
            return Explanation{std::format("Sets {} to {}.", t, v), std::format("Binds {} to {}.", t, v)};
        }
        if (value.is("None")) {
            return Explanation{std::format("Sets {} to `None`, which means it has no value yet.", t),
                               std::format("Binds {} to `None`.", t)};
        }
        if (value.size() == 1 && value[0].type == Tok::String) {
            return Explanation{std::format("Stores the text {} in {}.", v, t),
                               std::format("Binds {} to the string {}.", t, v)};
        }
        const auto list = insideBrackets(value, "[");
        const auto braces = insideBrackets(value, "{");
        if (!list && !braces) return std::nullopt;
        const Code inside = list ? *list : *braces;
        const bool isDictionary = braces && (inside.empty() || find(inside, Tok::Op, ":") ||
                                             inside[0].text == "**");
        const std::string kind = list ? "list" : isDictionary ? "dictionary" : "set";
        const std::string technical = kind == "dictionary" ? "dict" : kind;
        const std::string pairs =
            isDictionary ? " A dictionary keeps pairs: a key, and the value that goes with it." : "";
        if (inside.empty()) {
            return Explanation{std::format("Makes an empty {} called {}.{}", kind, t, pairs),
                               std::format("Binds {} to a new empty {}.", t, technical)};
        }
        if (find(inside, Tok::Keyword, "for")) {
            return Explanation{
                std::format("Builds a {} by going through other values, and calls it {}.", kind, t),
                std::format("Binds {} to the result of a {} comprehension.", t, technical)};
        }
        const std::vector<Code> items = split(inside, ",");
        const bool spread = std::ranges::any_of(
            items, [](const Code& c) { return !c.empty() && c[0].text.starts_with('*'); });
        const std::string size =
            spread ? "" : " with " + count(items.size(), isDictionary ? "pair" : "item",
                                           isDictionary ? "pairs" : "items");
        return Explanation{std::format("Makes a {}{} and calls it {}.{}", kind, size, t, pairs),
                           std::format("Binds {} to a new {}{}.", t, technical, size)};
    }

    // `t = name(...)` for calls that have better words than "works out".
    std::optional<Explanation> storedCall(const std::string& t, const Call& call) const {
        if (const Definition* made = definitionOf(call.name)) {
            if (made->isClass) {
                return Explanation{std::format("Makes a new {} and calls it {}.", quote(call.name), t),
                                   std::format("Binds {} to a new instance of {} (line {}).", t,
                                               quote(call.name), made->line)};
            }
            return Explanation{
                std::format("Runs the function {} from line {}{}, and stores what it gives back in {}.",
                            quote(call.name), made->line, with(call), t),
                std::format("Calls {} (line {}){} and binds the result to {}.", quote(call.name),
                            made->line, with(call), t)};
        }
        if (call.name == "input") {
            return Explanation{std::format("Waits for the user to type something, and stores it in {}.", t),
                               std::format("Binds {} to a line read from standard input, as a string.", t)};
        }
        if (call.name == "int" || call.name == "float") {
            const auto inner = asCall(call.arguments);
            if (inner && inner->name == "input") {
                return Explanation{
                    std::format("Waits for the user to type something, turns it into a {}, and stores "
                                "it in {}.", call.name == "int" ? "whole number" : "number", t),
                    std::format("Reads a line and binds {} to it as {}. Raises ValueError if the text is "
                                "not a number.", t, quote(call.name))};
            }
        }
        if (call.name == "len") {
            return Explanation{std::format("Finds how many items {} has, and stores that in {}.",
                                           quote(call.arguments), t),
                               std::format("Binds {} to the length of {}.", t, quote(call.arguments))};
        }
        return std::nullopt;
    }

    static std::string with(const Call& call) {
        return call.arguments.empty() ? "" : " with " + quote(call.arguments);
    }

    // A line that only does something, and does not store a result.
    Explanation expression(const Code& code) const {
        const std::string all = quote(code);
        if (code.is("...")) return {"Does nothing. It fills the space for now.", "Placeholder with no effect."};
        if (code[0].type == Tok::Keyword && code[0].text == "yield") {
            return {std::format("Hands back {}, then waits here until the next value is needed.",
                                code.size() > 1 ? quote(code.after(1)) : "nothing"),
                    std::format("Evaluates {} and suspends the generator.", all)};
        }
        if (code[0].type == Tok::Keyword && code[0].text == "await") {
            return {std::format("Runs {} and waits until it is done.", quote(code.after(1))),
                    std::format("Awaits {}.", quote(code.after(1)))};
        }
        const auto call = asCall(code);
        if (!call) {
            return {std::format("Works out {}, but does not keep the result.", all),
                    std::format("Evaluates {} and discards the result.", all)};
        }
        const std::string arguments = quote(call->arguments);
        if (const Definition* made = definitionOf(call->name)) {
            return {std::format("Runs {} {} from line {}{}.", made->isClass ? "the class" : "the function",
                                quote(call->name), made->line, with(*call)),
                    std::format("Calls {} (line {}){}.", quote(call->name), made->line, with(*call))};
        }
        if (call->name == "print") {
            if (call->arguments.empty()) {
                return {"Shows an empty line on the screen.", "Writes a newline to standard output."};
            }
            return {std::format("Shows {} on the screen.", arguments),
                    std::format("Prints {} to standard output.", arguments)};
        }
        if (call->name.ends_with(".append") && split(call->arguments, ",").size() == 1) {
            const std::string list = quote(std::string_view(call->name).substr(0, call->name.size() - 7));
            return {std::format("Adds {} to the end of {}.", arguments, list),
                    std::format("Appends {} to {}, in place.", arguments, list)};
        }
        return {std::format("Runs {}.", all), std::format("Calls {} and discards the result.", all)};
    }

    std::map<int, Explanation> lines_;
    std::unordered_map<std::string, Definition> definitions_;
    std::vector<int> loops_;                // STACK: header lines of the loops around us
    std::vector<Function> functions_;       // STACK: the functions around us
    std::string className_;                 // set while directly inside a class body
};

} // namespace

std::map<int, Explanation> explainLines(const Program& program) {
    return LineExplainer(program).take();
}

} // namespace ce
