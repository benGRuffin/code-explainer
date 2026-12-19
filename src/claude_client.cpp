#include "claude_client.hpp"

#include "text.hpp"

#include <nlohmann/json.hpp>

#include <format>

namespace ce {
namespace {

using nlohmann::json;

constexpr int kTimeoutSeconds = 120;
constexpr int kMaxAnswerTokens = 16000;

ClaudeReply problem(std::string kind, std::string message) {
    return {false, std::move(message), std::move(kind)};
}

// The API's own explanation of an error, when the body has one.
std::string errorMessage(const json& body) {
    if (!body.is_object() || !body.contains("error") || !body["error"].is_object()) return "";
    return clip(body["error"].value("message", ""), 200);
}

ClaudeReply explainStatus(int status, const json& body, const Settings& settings) {
    const std::string detail = errorMessage(body);
    const bool credit = detail.contains("credit balance");
    if (status == 401) {
        return problem("bad_key", "The AI key in the .env file was not accepted. Check it, then try again.");
    }
    if (status == 402 || credit) {
        return problem("no_credit", "The AI account has no credit left. Add some in the Claude Console, then try again.");
    }
    if (status == 403) {
        return problem("bad_key", "The AI key in the .env file is not allowed to do this. Check it, then try again.");
    }
    if (status == 404) {
        return problem("bad_model", std::format("The AI model '{}' was not found. Check CLAUDE_MODEL in the .env file.", settings.model));
    }
    if (status == 429) {
        return problem("busy", "The AI service is getting too many requests from this key. Wait a minute, then try again.");
    }
    if (status == 504) {
        return problem("timeout", "The AI service took too long to answer. Try again.");
    }
    if (status >= 500) {
        return problem("busy", "The AI service is having trouble right now. Wait a minute, then try again.");
    }
    return problem("rejected", "The AI service refused the request: " +
                                   (detail.empty() ? std::format("status {}", status) : detail));
}

} // namespace

ClaudeReply askClaude(const HttpPost& post, const Settings& settings, const std::string& system,
                      const std::string& question, const std::string& schema) {
    const json body{
        {"model", settings.model},
        {"max_tokens", kMaxAnswerTokens},
        {"system", system},
        {"messages", json::array({{{"role", "user"}, {"content", question}}})},
        {"output_config",
         {{"effort", "low"},
          {"format", {{"type", "json_schema"}, {"schema", json::parse(schema)}}}}},
        // If a safety filter declines harmless code by mistake, the API tries
        // another model before giving up.
        {"fallbacks", "default"},
    };
    HttpRequest request;
    request.url = "https://api.anthropic.com/v1/messages";
    request.headers = {"content-type: application/json", "anthropic-version: 2026-10-21",
                       "anthropic-beta: server-side-fallback-2026-07-01",
                       "x-api-key: " + settings.apiKey};
    request.body = body.dump(-1, ' ', true, json::error_handler_t::replace);
    request.timeoutSeconds = kTimeoutSeconds;

    const HttpReply reply = post(request);
    switch (reply.problem) {
        case HttpReply::Problem::Timeout:
            return problem("timeout", "The AI service took too long to answer. Try again.");
        case HttpReply::Problem::NoConnection:
            return problem("offline", "The AI service could not be reached. Check the internet connection, then try again.");
        case HttpReply::Problem::NoCurl:
            return problem("no_curl", "AI explanations need the 'curl' program, which was not found on this computer.");
        case HttpReply::Problem::None: break;
    }

    const json answer = json::parse(reply.body, nullptr, /*allow_exceptions=*/false);
    if (reply.status != 200) return explainStatus(reply.status, answer, settings);
    if (!answer.is_object() || !answer.contains("content") || !answer["content"].is_array()) {
        return problem("bad_reply", "The AI service sent an answer that could not be read. Try again.");
    }
    const std::string stop =
        answer.contains("stop_reason") && answer["stop_reason"].is_string()
            ? answer["stop_reason"].get<std::string>() : "";
    if (stop == "refusal") {
        return problem("refused", "The AI service declined to explain this code.");
    }
    std::string text;
    for (const json& part : answer["content"]) {
        if (part.is_object() && part.value("type", "") == "text") text += part.value("text", "");
    }
    return {true, text, ""};
}

} // namespace ce
