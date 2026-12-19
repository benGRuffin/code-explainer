// Settings from the .env file in the project folder.
#pragma once

#include <filesystem>
#include <string>

namespace ce {

struct Settings {
    std::string apiKey;                    // empty turns AI explanations off
    std::string model = "claude-opus-5-5";
};

// A missing file gives the defaults. The key is read only from this file, never
// from the computer's environment, so the app cannot spend money on a key that
// was set up for something else.
Settings readSettings(const std::filesystem::path& envFile);

} // namespace ce
