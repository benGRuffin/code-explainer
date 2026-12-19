#include "server.hpp"

#include "api.hpp"
#include "settings.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <iostream>

namespace ce {
namespace {

using nlohmann::json;

constexpr const char* kJson = "application/json";
constexpr std::size_t kMaxRequestBytes = 400'000;

void refuse(httplib::Response& response, int status, const std::string& message) {
    response.status = status;
    response.set_content(json{{"ok", false}, {"message", message}}.dump(), kJson);
}

// The page only ever talks to this computer. A request that names any other host
// comes from a web site trying to reach this app, perhaps to spend the user's AI
// credit, so it is refused.
bool comesFromThisComputer(const httplib::Request& request) {
    const std::string host = request.get_header_value("Host");
    const std::string name = host.substr(0, host.find(':'));
    return name == "localhost" || name == "127.0.0.1";
}

// Reads {"code": "...", ...}. Returns null JSON after refusing a bad request.
// Other sites cannot send this content type without permission, which this
// server never gives.
json readBody(const httplib::Request& request, httplib::Response& response) {
    if (!request.get_header_value("Content-Type").starts_with(kJson)) {
        refuse(response, 415, "The request must be JSON.");
        return nullptr;
    }
    json body = json::parse(request.body, nullptr, false);
    if (!body.is_object() || !body.contains("code") || !body["code"].is_string()) {
        refuse(response, 400, "The request must hold some code.");
        return nullptr;
    }
    return body;
}

} // namespace

void addRoutes(httplib::Server& server, Explainer& explainer, const std::filesystem::path& root) {
    server.set_payload_max_length(kMaxRequestBytes);
    // httplib lets two programs share a port. Then a second copy of this app would
    // seem to start, and the browser could reach either one. Ask for the port alone.
    server.set_socket_options([](socket_t socket) {
#ifdef _WIN32
        httplib::set_socket_opt(socket, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 1);
#else
        httplib::set_socket_opt(socket, SOL_SOCKET, SO_REUSEADDR, 1);
#endif
    });
    server.set_default_headers({
        {"Cache-Control", "no-cache"},
        {"X-Content-Type-Options", "nosniff"},
        {"Content-Security-Policy",
         "default-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; "
         "frame-ancestors 'none'"},
    });
    server.set_pre_routing_handler([](const httplib::Request& request, httplib::Response& response) {
        if (comesFromThisComputer(request)) return httplib::Server::HandlerResponse::Unhandled;
        refuse(response, 403, "This app only answers its own page.");
        return httplib::Server::HandlerResponse::Handled;
    });

    server.Get("/api/examples", [&explainer](const httplib::Request&, httplib::Response& response) {
        json list = json::array();
        for (const Example& e : explainer.examples()) {
            list.push_back({{"title", e.title}, {"code", e.code}});
        }
        response.set_content(list.dump(), kJson);
    });

    server.Post("/api/analyze", [](const httplib::Request& request, httplib::Response& response) {
        const json body = readBody(request, response);
        if (body.is_null()) return;
        response.set_content(analyzeToJson(body["code"].get<std::string>()), kJson);
    });

    server.Post("/api/explain",
                [&explainer, &root](const httplib::Request& request, httplib::Response& response) {
        const json body = readBody(request, response);
        if (body.is_null()) return;
        const std::string code = body["code"].get<std::string>();
        if (!isValidCode(code)) return refuse(response, 400, "This code has an error in it.");
        const bool technical = body.contains("level") && body["level"] == "technical";
        // The settings are read each time, so a new key works without a restart.
        const Explanations e =
            explainer.explain(code, technical ? Level::Technical : Level::Beginner,
                              readSettings(root / ".env"));
        response.set_content(explanationsToJson(e), kJson);
    });

    server.set_mount_point("/", (root / "web").string());
}

bool runServer(Explainer& explainer, const std::filesystem::path& root, int port) {
    httplib::Server server;
    addRoutes(server, explainer, root);
    if (!server.bind_to_port("127.0.0.1", port)) return false;
    const bool hasKey = !readSettings(root / ".env").apiKey.empty();
    std::cout << "Code Explainer is running. Open this address in a browser:\n\n"
              << "    http://localhost:" << port << "\n\n"
              << "AI explanations: "
              << (hasKey ? "on" : "off (no key in .env; the built-in examples still have them)")
              << "\nPress Ctrl+C, or Stop in CLion, to quit." << std::endl;
    server.listen_after_bind();
    return true;
}

} // namespace ce
