// The answer that the page asks for, as JSON text.
#pragma once

#include "examples.hpp"

#include <string>
#include <vector>

namespace ce {

// The graphs, the analysis, an explanation of each line, and the links between
// lines and nodes. Code that matches one of `examples` gets that example's own
// explanations. Never throws for bad code, which gives
// {"ok": false, "error": {"line": ..., "message": ...}}.
std::string analyzeToJson(const std::string& source, const std::vector<Example>& examples = {});

} // namespace ce
