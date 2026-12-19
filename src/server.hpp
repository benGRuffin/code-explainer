// The web server: gives the browser the page, and answers its two questions.
#pragma once

#include "explain.hpp"

#include <filesystem>

namespace httplib {
class Server;
}

namespace ce {

// `root` is the project folder, which holds web/ and .env. `explainer` and
// `root` must outlive the server.
void addRoutes(httplib::Server& server, Explainer& explainer, const std::filesystem::path& root);

// Runs until the program is stopped. Returns false if the port is taken.
bool runServer(Explainer& explainer, const std::filesystem::path& root, int port);

} // namespace ce
