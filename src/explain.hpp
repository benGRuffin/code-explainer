// Explains each line of a program with fixed rules. A rule looks at the kind of
// statement, and at a few words inside it, and fills in a sentence. The same code
// always gets the same explanation, and nothing leaves the computer.
#pragma once

#include "ast.hpp"

#include <map>
#include <string>

namespace ce {

// One explanation in both wordings. `Names between backticks` are code.
struct Explanation {
    std::string beginner;
    std::string technical;
};

// Line number -> explanation, for every line where a statement starts. When
// statements share a line, their explanations are joined.
std::map<int, Explanation> explainLines(const Program& program);

} // namespace ce
