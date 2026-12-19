// Sends one question to the Claude API and returns the text of the answer.
//
// Anthropic has no official C++ library, so this uses the web API directly. The
// web call itself is passed in as a function. The app passes curlPost(), and the
// tests pass a fake, so no test needs a key or a network.
#pragma once

#include "settings.hpp"

#include <functional>
#include <string>
#include <vector>

namespace ce {

struct HttpRequest {
    std::string url;
    std::vector<std::string> headers;
    std::string body;
    int timeoutSeconds = 0;
};

struct HttpReply {
    enum class Problem { None, Timeout, NoConnection, NoCurl };
    Problem problem = Problem::None;
    int status = 0;  // the HTTP status, when problem is None
    std::string body;
};

using HttpPost = std::function<HttpReply(const HttpRequest&)>;

// Runs the `curl` program, which Windows 10 and 11, macOS and most Linux systems
// include. The key and the code are sent to curl through a pipe, never on its
// command line, where other programs could read them.
HttpReply curlPost(const HttpRequest& request);

struct ClaudeReply {
    bool ok = false;
    std::string text;       // the answer when ok, else a message for the user
    std::string kind;       // a short name for the problem, such as "bad_key"
};

// `schema` is a JSON Schema, as text, that the answer must follow.
ClaudeReply askClaude(const HttpPost& post, const Settings& settings, const std::string& system,
                      const std::string& question, const std::string& schema);

} // namespace ce
