// A recursive-descent parser for Python 3.12: one function for each grammar
// rule, and rules that contain other rules call them.
#pragma once

#include "ast.hpp"
#include "lexer.hpp"

#include <string_view>

namespace ce {

// Throws SyntaxError, naming the line, when the text is not valid Python.
Program parseProgram(std::string_view source);

} // namespace ce
