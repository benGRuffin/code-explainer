// The web server over a real local connection, with the AI still replaced by a
// fake.
#include "helpers.hpp"
#include "server.hpp"

#include <doctest/doctest.h>
#include <httplib.h>
#include <nlohmann/json.hpp>

#include <thread>

using nlohmann::json;

namespace {

// Runs the app on a free port for as long as it exists.
class RunningApp {
public:
    RunningApp()
        : root_(PROJECT_DIR),
          explainer_([](const ce::HttpRequest&) {
              return ce::HttpReply{ce::HttpReply::Problem::Timeout, 0, ""};
          }, ce::loadExamples(root_ / "data" / "examples")) {
        ce::addRoutes(server_, explainer_, root_);
        port_ = server_.bind_to_any_port("127.0.0.1");
        thread_ = std::thread([this] { server_.listen_after_bind(); });
        server_.wait_until_ready();
    }
    ~RunningApp() {
        server_.stop();
        thread_.join();
    }

    httplib::Client client() const { return httplib::Client("127.0.0.1", port_); }
    int port() const { return port_; }

private:
    std::filesystem::path root_;
    ce::Explainer explainer_;
    httplib::Server server_;
    int port_ = 0;
    std::thread thread_;
};

std::string withCode(const std::string& code) { return json{{"code", code}}.dump(); }

} // namespace

TEST_CASE("server: it gives out the page and its libraries") {
    RunningApp app;
    auto client = app.client();
    for (const char* path : {"/", "/app.js", "/style.css", "/vendor/mermaid/mermaid.min.js",
                             "/vendor/codemirror/codemirror.js"}) {
        CAPTURE(path);
        const auto r = client.Get(path);
        REQUIRE(r);
        CHECK(r->status == 200);
        CHECK(r->body.size() > 100);
    }
}

TEST_CASE("server: files outside web/ are not given out") {
    RunningApp app;
    auto client = app.client();
    for (const char* path : {"/../.env.example", "/..%2f.env.example", "/%2e%2e/README.md",
                             "/../CMakeLists.txt", "/..\\CMakeLists.txt"}) {
        CAPTURE(path);
        const auto r = client.Get(path);
        if (r) CHECK(r->status >= 400);
    }
}

TEST_CASE("server: code goes in, graphs and explanations come out") {
    RunningApp app;
    auto client = app.client();
    const auto analysis = client.Post("/api/analyze", withCode("x = 1\n"), "application/json");
    REQUIRE(analysis);
    CHECK(json::parse(analysis->body)["graphs"].size() == 1);

    const json examples = json::parse(client.Get("/api/examples")->body);
    const auto saved = client.Post("/api/explain", withCode(examples[0]["code"]), "application/json");
    REQUIRE(saved);
    CHECK(json::parse(saved->body)["source"] == "saved");
}

TEST_CASE("server: the deepest allowed nesting fits on a worker thread") {
    RunningApp app;
    auto client = app.client();
    const std::string deep = "x = " + std::string(98, '(') + "1" + std::string(98, ')') + "\n";
    std::string blocks;
    for (std::size_t i = 0; i < 99; ++i) blocks += std::string(i, ' ') + "if x:\n";
    blocks += std::string(99, ' ') + deep;
    const auto r = client.Post("/api/analyze", withCode(blocks), "application/json");
    REQUIRE(r);
    CHECK(json::parse(r->body)["ok"] == true);
}

TEST_CASE("server: a second copy on the same port says so instead of starting") {
    RunningApp app;
    httplib::Server second;
    ce::Explainer explainer(ce::curlPost, {});
    ce::addRoutes(second, explainer, PROJECT_DIR);
    CHECK_FALSE(second.bind_to_port("127.0.0.1", app.port()));
}

TEST_CASE("server: bad requests and other web sites are refused") {
    RunningApp app;
    auto client = app.client();
    CHECK(client.Post("/api/analyze", "{", "application/json")->status == 400);
    CHECK(client.Post("/api/analyze", "{\"code\": 5}", "application/json")->status == 400);
    CHECK(client.Post("/api/explain", withCode("if"), "application/json")->status == 400);
    CHECK(client.Post("/api/analyze", withCode("x = 1"), "text/plain")->status == 415);
    const httplib::Headers elsewhere{{"Host", "evil.example"}};
    CHECK(client.Get("/api/examples", elsewhere)->status == 403);
    const auto big = client.Post("/api/analyze", std::string(500'000, 'x'), "application/json");
    if (big) CHECK(big->status == 413);
}
