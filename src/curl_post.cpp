#include "claude_client.hpp"

#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>

#ifdef _WIN32
#define CE_POPEN(command) _popen(command, "wb")
#define CE_PCLOSE(pipe) _pclose(pipe)
#else
#include <sys/wait.h>
#define CE_POPEN(command) popen(command, "w")
#define CE_PCLOSE(pipe) exitCode(pclose(pipe))
#endif

namespace ce {
namespace {

#ifndef _WIN32
int exitCode(int status) { return WIFEXITED(status) ? WEXITSTATUS(status) : -1; }
#endif

// A file name for curl's output. The file is deleted when this goes away.
class TemporaryFile {
public:
    TemporaryFile() {
        std::random_device random;
        path_ = std::filesystem::temp_directory_path() /
                std::format("code-explainer-{:08x}{:08x}.txt", random(), random());
    }
    ~TemporaryFile() {
        std::error_code ignored;
        std::filesystem::remove(path_, ignored);
    }
    TemporaryFile(const TemporaryFile&) = delete;
    TemporaryFile& operator=(const TemporaryFile&) = delete;

    const std::filesystem::path& path() const { return path_; }
    std::string read() const {
        std::ifstream in(path_, std::ios::binary);
        return {std::istreambuf_iterator<char>(in), {}};
    }

private:
    std::filesystem::path path_;
};

// One line of a curl config file. Quotes and backslashes are escaped, so a value
// can never end early and add an option of its own.
std::string option(const std::string& name, const std::string& value) {
    std::string out = name + " = \"";
    for (const char c : value) {
        if (c == '\n' || c == '\r' || c == '\0') continue;
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"\n";
}

} // namespace

HttpReply curlPost(const HttpRequest& request) {
    std::string config = option("url", request.url);
    for (const std::string& header : request.headers) config += option("header", header);
    config += option("data-binary", request.body);
    config += option("connect-timeout", "10");
    config += option("max-time", std::to_string(request.timeoutSeconds));
    config += "silent\n";
    config += "write-out = \"\\n%{http_code}\"\n";  // the status goes on the last line

    const TemporaryFile output;
    // -q ignores the user's own curl settings, and -K - reads ours from the pipe.
    const std::string command = "curl -q -K - > \"" + output.path().string() + "\"";
    std::FILE* pipe = CE_POPEN(command.c_str());
    if (pipe == nullptr) return {HttpReply::Problem::NoCurl, 0, ""};
    std::fwrite(config.data(), 1, config.size(), pipe);
    const int code = CE_PCLOSE(pipe);

    if (code == 28) return {HttpReply::Problem::Timeout, 0, ""};
    if (code == 1 || code == 127 || code == 9009) return {HttpReply::Problem::NoCurl, 0, ""};
    const std::string text = output.read();
    const std::size_t lastLine = text.rfind('\n');
    if (code != 0 || lastLine == std::string::npos) {
        return {HttpReply::Problem::NoConnection, 0, ""};
    }
    return {HttpReply::Problem::None, std::atoi(text.c_str() + lastLine + 1),
            text.substr(0, lastLine)};
}

} // namespace ce
