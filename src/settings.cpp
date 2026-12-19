#include "settings.hpp"

#include "text.hpp"

#include <fstream>
#include <string_view>

namespace ce {

Settings readSettings(const std::filesystem::path& envFile) {
    Settings settings;
    std::ifstream in(envFile);
    for (std::string line; std::getline(in, line);) {
        std::string_view text = trim(line);
        if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);  // added by Notepad
        const std::size_t equals = text.find('=');
        if (text.starts_with('#') || equals == std::string_view::npos) continue;
        const std::string_view name = trim(text.substr(0, equals));
        std::string_view value = trim(text.substr(equals + 1));
        if (value.size() >= 2 && (value.front() == '"' || value.front() == '\'') &&
            value.back() == value.front()) {
            value = value.substr(1, value.size() - 2);
        }
        if (value.empty()) continue;
        if (name == "ANTHROPIC_API_KEY") settings.apiKey = value;
        if (name == "CLAUDE_MODEL") settings.model = value;
    }
    return settings;
}

} // namespace ce
