// The two answers the page asks for, as JSON text.
#pragma once

#include "explain.hpp"

#include <string>

namespace ce {

// The graphs, the analysis and the links between lines and nodes. Never throws:
// bad code gives {"ok": false, "error": {"line": ..., "message": ...}}.
std::string analyzeToJson(const std::string& source);

std::string explanationsToJson(const Explanations& explanations);

// True when the code is valid, so that only real code is sent to the AI.
bool isValidCode(const std::string& source);

} // namespace ce
