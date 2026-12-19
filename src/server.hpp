// The web server: gives the browser the page, and answers its questions.
#pragma once

#include "examples.hpp"

#include <filesystem>
#include <vector>

namespace httplib {
class Server;
}

namespace ce {

// `root` is the project folder, which holds web/. `examples` must outlive the
// server.
void addRoutes(httplib::Server& server, const std::vector<Example>& examples,
               const std::filesystem::path& root);

// Runs until the program is stopped. Returns false if the port is taken.
bool runServer(const std::vector<Example>& examples, const std::filesystem::path& root, int port);

} // namespace ce
