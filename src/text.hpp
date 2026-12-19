// Small text helpers.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace ce {

// Shortens text to at most `maxCharacters` and adds an ellipsis. Counts whole
// UTF-8 characters, so a letter such as é is never cut in half.
std::string clip(std::string_view text, std::size_t maxCharacters);

std::string_view trim(std::string_view text);

} // namespace ce
