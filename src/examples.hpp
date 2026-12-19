// The example programs in data/examples, each with explanations that were written
// in advance. They say more than the fixed rules can, such as why a line is there.
#pragma once

#include "explain.hpp"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace ce {

struct Example {
    std::string title;
    std::string code;
    Explanation summary;
    std::map<int, Explanation> lines;
};

// Reads every NAME.py in the folder together with its NAME.json. Throws
// std::runtime_error, naming the file, if one is broken or misses a line.
std::vector<Example> loadExamples(const std::filesystem::path& folder);

// The example with this code, or null. Line endings and blank space at the end do
// not matter.
const Example* findExample(const std::vector<Example>& examples, const std::string& code);

} // namespace ce
