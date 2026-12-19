// Starts the app. Usage: code_explainer [--port NUMBER]
#include "server.hpp"

#include <charconv>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string_view>
#include <vector>

namespace {

constexpr int kDefaultPort = 8277;

// The folder that holds web/ and data/. The current folder wins, so a copy of
// the project can be moved. Otherwise it is where the project was built from.
std::filesystem::path findProjectFolder() {
    const std::filesystem::path here = std::filesystem::current_path();
    return std::filesystem::exists(here / "web" / "index.html") ? here : PROJECT_DIR;
}

} // namespace

int main(int argc, char* argv[]) {
    int port = kDefaultPort;
    if (argc > 1) {
        const std::string_view value = argc == 3 ? argv[2] : "";
        const auto result = std::from_chars(value.data(), value.data() + value.size(), port);
        if (std::string_view(argv[1]) != "--port" || value.empty() || result.ec != std::errc{} ||
            result.ptr != value.data() + value.size() || port < 1 || port > 65535) {
            std::cerr << "Usage: code_explainer [--port NUMBER]\n";
            return 2;
        }
    }
    try {
        const std::filesystem::path root = findProjectFolder();
        const std::vector<ce::Example> examples = ce::loadExamples(root / "data" / "examples");
        if (!ce::runServer(examples, root, port)) {
            std::cerr << "Port " << port << " is already in use. Is the app running in another "
                      << "window? If not, try another port: code_explainer --port " << port + 1
                      << "\n";
            return 1;
        }
    } catch (const std::exception& e) {
        std::cerr << "Could not start: " << e.what() << "\n";
        return 1;
    }
}
