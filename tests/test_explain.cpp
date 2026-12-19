// Explanations, with the AI's web call replaced by a fake. No test here needs a
// key or a network.
#include "api.hpp"
#include "explain.hpp"
#include "helpers.hpp"
#include "lru_cache.hpp"
#include "settings.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cstdio>
#include <filesystem>
#include <fstream>

using nlohmann::json;

namespace {

const std::string kCode = "x = 1\nprint(x)\n";
const ce::Settings kWithKey{"test-key", "test-model"};

// Plays the part of the AI service: gives each reply in turn and keeps the
// requests, so a test can look at what was sent.
struct FakeService {
    std::vector<ce::HttpReply> replies;
    std::vector<ce::HttpRequest> requests;

    ce::HttpPost post() {
        return [this](const ce::HttpRequest& request) {
            requests.push_back(request);
            return replies.at(std::min(requests.size(), replies.size()) - 1);
        };
    }
};

ce::HttpReply answer(const std::string& text, const std::string& stop = "end_turn") {
    const json body{{"stop_reason", stop},
                    {"content", json::array({{{"type", "thinking"}, {"thinking", ""}},
                                             {{"type", "text"}, {"text", text}}})}};
    return {ce::HttpReply::Problem::None, 200, body.dump()};
}

ce::HttpReply httpError(int status, const std::string& message) {
    return {ce::HttpReply::Problem::None, status,
            json{{"type", "error"}, {"error", {{"type", "x"}, {"message", message}}}}.dump()};
}

const std::string kGood =
    R"({"summary":"Prints 1.","lines":[{"line":1,"explanation":"Sets x."},{"line":2,"explanation":"Prints x."}]})";

ce::Explanations explainWith(FakeService& service, const std::string& code = kCode) {
    ce::Explainer explainer(service.post(), {});
    return explainer.explain(code, ce::Level::Beginner, kWithKey);
}

} // namespace

TEST_CASE("explain: every line of code gets exactly one explanation") {
    FakeService service{{answer(kGood)}, {}};
    const auto e = explainWith(service);
    REQUIRE(e.ok);
    CHECK(e.source == "ai");
    CHECK(e.summary == "Prints 1.");
    CHECK(e.lines == std::map<int, std::string>{{1, "Sets x."}, {2, "Prints x."}});
    CHECK(e.missing.empty());
}

TEST_CASE("explain: the request holds the code, the key and the answer's shape") {
    FakeService service{{answer(kGood)}, {}};
    explainWith(service);
    REQUIRE(service.requests.size() == 1);
    const json body = json::parse(service.requests[0].body);
    CHECK(body["model"] == "test-model");
    CHECK(body["output_config"]["format"]["type"] == "json_schema");
    CHECK(body["messages"][0]["content"].get<std::string>().contains("1| x = 1\n2| print(x)\n"));
    CHECK(body["messages"][0]["content"].get<std::string>().contains("these lines: 1, 2."));
    CHECK(std::ranges::count(service.requests[0].headers, "x-api-key: test-key") == 1);
    CHECK_FALSE(service.requests[0].body.contains("test-key"));
}

TEST_CASE("explain: the two levels ask for different wording") {
    FakeService service{{answer(kGood)}, {}};
    ce::Explainer explainer(service.post(), {});
    explainer.explain(kCode, ce::Level::Beginner, kWithKey);
    explainer.explain(kCode, ce::Level::Technical, kWithKey);
    REQUIRE(service.requests.size() == 2);
    CHECK(service.requests[0].body.contains("new to programming"));
    CHECK(service.requests[1].body.contains("The reader is a programmer"));
}

TEST_CASE("explain: an answer inside a code fence is still read") {
    const auto e = ce::readAnswer("Here you go:\n```json\n" + kGood + "\n```\n", {1, 2});
    CHECK(e.ok);
    CHECK(e.lines.size() == 2);
}

TEST_CASE("explain: extra, repeated, empty and badly typed items are handled") {
    const auto e = ce::readAnswer(
        R"({"summary":5,"lines":[{"line":1,"explanation":"first"},{"line":1,"explanation":"again"},
            {"line":9,"explanation":"no such line"},{"line":"2","explanation":"text number"},
            {"line":3,"explanation":"  "},{"explanation":"none"},7,null]})",
        {1, 2, 3});
    CHECK(e.ok);
    CHECK(e.lines == std::map<int, std::string>{{1, "first"}});
    CHECK(e.missing == std::vector<int>{2, 3});
}

TEST_CASE("explain: nonsense answers are a clear problem, never a crash") {
    for (const char* text : {"", "sorry", "{", "}{", "[]", "{\"lines\": {}}", "{\"lines\": [", "null"}) {
        CAPTURE(text);
        const auto e = ce::readAnswer(text, {1});
        CHECK_FALSE(e.ok);
        CHECK(e.problem == "bad_reply");
    }
}

TEST_CASE("explain: an unusable answer is retried once, and only once") {
    FakeService recovers{{answer("oops"), answer(kGood)}, {}};
    CHECK(explainWith(recovers).ok);
    CHECK(recovers.requests.size() == 2);

    FakeService never{{answer("oops")}, {}};
    const auto e = explainWith(never);
    CHECK_FALSE(e.ok);
    CHECK(e.problem == "bad_reply");
    CHECK(never.requests.size() == 2);
}

TEST_CASE("explain: an incomplete answer is kept, and the gap is named") {
    const std::string partial = R"({"summary":"s","lines":[{"line":2,"explanation":"Prints x."}]})";
    FakeService service{{answer(partial), httpError(500, "down")}, {}};
    const auto e = explainWith(service);
    CHECK(e.ok);
    CHECK(e.missing == std::vector<int>{1});
}

TEST_CASE("explain 8: timeout and bad key give a message, and the diagram still works") {
    struct Case {
        ce::HttpReply reply;
        const char* problem;
        const char* message;
    };
    const Case cases[] = {
        {{ce::HttpReply::Problem::Timeout, 0, ""}, "timeout", "took too long"},
        {{ce::HttpReply::Problem::NoConnection, 0, ""}, "offline", "could not be reached"},
        {{ce::HttpReply::Problem::NoCurl, 0, ""}, "no_curl", "'curl' program"},
        {httpError(401, "invalid x-api-key"), "bad_key", "was not accepted"},
        {httpError(400, "Your credit balance is too low"), "no_credit", "no credit left"},
        {httpError(404, "model: test-model"), "bad_model", "test-model"},
        {httpError(429, "slow down"), "busy", "too many requests"},
        {httpError(529, "overloaded"), "busy", "having trouble"},
        {{ce::HttpReply::Problem::None, 502, "<html>not json</html>"}, "busy", "having trouble"},
        {{ce::HttpReply::Problem::None, 200, "not json"}, "bad_reply", "could not be read"},
        {answer("", "refusal"), "refused", "declined"},
    };
    for (const Case& c : cases) {
        CAPTURE(c.problem);
        FakeService service{{c.reply}, {}};
        const auto e = explainWith(service);
        CHECK_FALSE(e.ok);
        CHECK(e.problem == c.problem);
        CHECK(e.message.contains(c.message));
        CHECK(service.requests.size() == 1);  // the user decides whether to try again
    }
    // The diagram does not depend on any of this.
    CHECK(json::parse(ce::analyzeToJson(kCode))["graphs"][0]["mermaid"].get<std::string>().contains("flowchart"));
}

TEST_CASE("explain: without a key the service is never called") {
    FakeService service{{answer(kGood)}, {}};
    ce::Explainer explainer(service.post(), {});
    const auto e = explainer.explain(kCode, ce::Level::Beginner, ce::Settings{});
    CHECK_FALSE(e.ok);
    CHECK(e.problem == "no_key");
    CHECK(service.requests.empty());
}

TEST_CASE("explain: the same code is asked about once, and failures are not kept") {
    FakeService service{{httpError(500, "down"), answer(kGood)}, {}};
    ce::Explainer explainer(service.post(), {});
    CHECK_FALSE(explainer.explain(kCode, ce::Level::Beginner, kWithKey).ok);
    CHECK(explainer.explain(kCode, ce::Level::Beginner, kWithKey).source == "ai");
    CHECK(explainer.explain(kCode + "\n\n", ce::Level::Beginner, kWithKey).source == "cache");
    CHECK(service.requests.size() == 2);
}

TEST_CASE("examples: all have saved explanations for every line, and need no key") {
    FakeService service{{answer(kGood)}, {}};
    ce::Explainer explainer(service.post(), ce::loadExamples(std::string(PROJECT_DIR) + "/data/examples"));
    REQUIRE(explainer.examples().size() >= 3);
    for (const ce::Example& example : explainer.examples()) {
        CAPTURE(example.id);
        for (const ce::Level level : {ce::Level::Beginner, ce::Level::Technical}) {
            const auto e = explainer.explain(example.code, level, ce::Settings{});
            REQUIRE(e.ok);
            CHECK(e.source == "saved");
            CHECK(e.lines.size() == chartOf(example.code).lines.size());
        }
    }
    CHECK(service.requests.empty());
}

TEST_CASE("cache: the entry unused for longest is dropped first") {
    ce::LruCache<int> cache(2);
    cache.put("a", 1);
    cache.put("b", 2);
    CHECK(cache.get("a") == 1);  // now b is the oldest
    cache.put("c", 3);
    CHECK_FALSE(cache.get("b").has_value());
    CHECK(cache.get("a") == 1);
    CHECK(cache.get("c") == 3);
    cache.put("a", 10);
    CHECK(cache.get("a") == 10);
    CHECK(cache.size() == 2);
}

TEST_CASE("settings: the .env file is read, and a missing one is fine") {
    const auto path = std::filesystem::temp_directory_path() / "code-explainer-test.env";
    {
        std::ofstream out(path, std::ios::binary);
        out << "# note\r\nANTHROPIC_API_KEY = \"abc=123\"\r\nCLAUDE_MODEL=\r\nOTHER=x\r\n";
    }
    const ce::Settings s = ce::readSettings(path);
    std::filesystem::remove(path);
    CHECK(s.apiKey == "abc=123");
    CHECK(s.model == "claude-opus-5-5");  // an empty value keeps the default
    CHECK(ce::readSettings(path).apiKey.empty());
}
