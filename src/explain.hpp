// Plain-language explanations, one for each line of code.
//
// They come from the first of these that has them: the saved explanations of the
// built-in examples, the cache, then the Claude API.
#pragma once

#include "claude_client.hpp"
#include "lru_cache.hpp"
#include "settings.hpp"

#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace ce {

enum class Level { Beginner, Technical };

struct Explanations {
    bool ok = false;
    std::string source;               // "saved", "cache" or "ai"
    std::string summary;
    std::map<int, std::string> lines; // line number -> its one explanation
    std::vector<int> missing;         // lines the AI skipped, even after a retry

    std::string problem;              // when not ok: "no_key", "timeout", ...
    std::string message;              // when not ok: what to tell the user
};

struct Example {
    std::string id;
    std::string title;
    std::string code;
    Explanations beginner;
    Explanations technical;
};

// Reads every NAME.py in the folder together with its NAME.json. Throws
// std::runtime_error, naming the file, if one is broken.
std::vector<Example> loadExamples(const std::filesystem::path& folder);

// Turns the AI's answer into explanations for exactly the lines in `wanted`.
// Extra lines are dropped, the first of any duplicates wins, and lines with no
// answer are listed as missing. Never throws, whatever the text is.
Explanations readAnswer(const std::string& text, const std::vector<int>& wanted);

class Explainer {
public:
    Explainer(HttpPost post, std::vector<Example> examples);

    // `source` must be valid Python. May be called from several threads.
    Explanations explain(const std::string& source, Level level, const Settings& settings);

    const std::vector<Example>& examples() const { return examples_; }

private:
    HttpPost post_;
    std::vector<Example> examples_;
    std::unordered_map<std::string, std::size_t> exampleOfCode_;
    std::mutex mutex_;  // guards cache_
    LruCache<Explanations> cache_{100};
};

} // namespace ce
