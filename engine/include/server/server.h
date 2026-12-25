#pragma once

#include "loader/download.h"
#include "sched/engine.h"

#include <filesystem>
#include <memory>

namespace homefire {

// Answers web requests in the form that docs/api.md describes, and sends the app to the browser. It only
// listens on this computer, and refuses requests that come from a website.
class Server {
 public:
  static constexpr int usual_port = 4663;

  // Takes the port right away, or any free one if it is 0. Throws Error if another program has it. The
  // engine has to outlive this. `app` is the folder with the app's files. Without it, there is only the API.
  Server(Engine& engine, int port, DownloadOptions downloads = {}, const std::filesystem::path& app = {});
  ~Server();
  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;

  int port() const { return port_; }

  // Answers requests until `stop` is called.
  void run();

  // Can be called from another thread. Stop the engine first, so that every answer comes to an end.
  // Whoever is still reading one gets up to a second to hear about it.
  void stop();

 private:
  struct Http;  // keeps the web server library out of this header

  void add_app(const std::filesystem::path& folder);
  void add_routes();

  Engine& engine_;
  std::unique_ptr<Http> http_;
  int port_ = 0;
};

}  // namespace homefire
