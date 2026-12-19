#include "examples.hpp"

#include "cfg.hpp"
#include "lexer.hpp"
#include "parser.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace ce {
namespace {

using nlohmann::json;

std::string readAll(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + path.string());
    return {std::istreambuf_iterator<char>(in), {}};
}

std::string withoutBlankEnd(const std::string& source) {
    const std::string text = normalizeNewlines(source);
    return text.substr(0, text.find_last_not_of(" \t\n") + 1);
}

Example loadExample(const std::filesystem::path& file) {
    Example example;
    example.code = normalizeNewlines(readAll(file));
    std::filesystem::path details = file;
    details.replace_extension(".json");
    const json saved = json::parse(readAll(details));
    example.title = saved.at("title");
    for (const auto& [level, wording] : {std::pair{"beginner", &Explanation::beginner},
                                         std::pair{"technical", &Explanation::technical}}) {
        example.summary.*wording = saved.at(level).at("summary");
        for (const json& item : saved.at(level).at("lines")) {
            example.lines[item.at("line").get<int>()].*wording = item.at("explanation");
        }
    }
    for (const CodeLine& line : buildFlowChart(parseProgram(example.code)).lines) {
        const auto found = example.lines.find(line.line);
        if (found == example.lines.end() || found->second.beginner.empty() ||
            found->second.technical.empty()) {
            throw std::runtime_error(std::format("line {} has no explanation", line.line));
        }
    }
    return example;
}

} // namespace

std::vector<Example> loadExamples(const std::filesystem::path& folder) {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() == ".py") files.push_back(entry.path());
    }
    std::ranges::sort(files);

    std::vector<Example> examples;
    for (const std::filesystem::path& file : files) {
        try {
            examples.push_back(loadExample(file));
        } catch (const std::exception& e) {
            throw std::runtime_error(std::format("the example {} is broken: {}", file.string(), e.what()));
        }
    }
    return examples;
}

const Example* findExample(const std::vector<Example>& examples, const std::string& code) {
    const std::string wanted = withoutBlankEnd(code);
    const auto found = std::ranges::find_if(
        examples, [&](const Example& e) { return withoutBlankEnd(e.code) == wanted; });
    return found == examples.end() ? nullptr : &*found;
}

} // namespace ce
