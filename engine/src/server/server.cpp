#include "server/server.h"

#include "core/error.h"
#include "core/paths.h"
#include "core/version.h"
#include "server/chat_store.h"
#include "server/endpoints.h"

#include <sys/socket.h>

#include <atomic>
#include <chrono>
#include <exception>
#include <format>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace homefire {
namespace {

constexpr std::size_t largest_request = 1'000'000;

// What the browser may do for the app: use the app's own files and talk to this server, and nothing else. So
// even if text from a model ever got into the page as code, it couldn't run, load anything or send anything.
constexpr const char* app_rules =
    "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; "
    "base-uri 'none'; form-action 'none'; frame-ancestors 'none'";

// Whether a request comes from our own app or from a program on this computer, and not from a website.
bool is_from_here(const httplib::Request& request, int port) {
  const auto is_ours = [port](std::string_view address) {
    return address == std::format("127.0.0.1:{}", port) || address == std::format("localhost:{}", port);
  };
  // The address that the browser believes it is talking to. A website can make its own name lead to this
  // computer, but it can't change what is written here.
  if (request.get_header_value_count("Host") != 1 || !is_ours(request.get_header_value("Host"))) return false;

  // Browsers say which page is asking, for everything except plain reading.
  for (std::size_t i = 0; i < request.get_header_value_count("Origin"); ++i) {
    const std::string origin = request.get_header_value("Origin", "", i);
    constexpr std::string_view scheme = "http://";
    if (!origin.starts_with(scheme) || !is_ours(std::string_view(origin).substr(scheme.size()))) return false;
  }
  // For plain reading, such as an image, there is at least this. "none" means that a person typed the address.
  const std::string site = request.get_header_value("Sec-Fetch-Site");
  return site.empty() || site == "same-origin" || site == "none";
}

}  // namespace

Reply health(const EngineStatus& status) {
  const auto name = [&] {
    switch (status.state) {
      case EngineStatus::State::no_model: return "no_model";
      case EngineStatus::State::loading: return "loading";
      case EngineStatus::State::ready: return "ready";
      case EngineStatus::State::failed: return "failed";
    }
    return "failed";
  };
  Reply result = {{"status", name()}, {"model", nullptr}, {"version", version()}};
  if (!status.model.empty()) result["model"] = status.model;
  if (!status.problem.empty()) result["message"] = status.problem;
  return result;
}

struct Server::Http {
  explicit Http(DownloadOptions downloads) : downloader(std::move(downloads)) {}

  std::atomic<int> open_answers = 0;
  ChatStore chats{user_data_folder() / "chats"};
  Downloader downloader;
  httplib::Server server;
};

Server::Server(Engine& engine, int port, DownloadOptions downloads, const std::filesystem::path& app)
    : engine_(engine), http_(std::make_unique<Http>(std::move(downloads))) {
  httplib::Server& server = http_->server;
  // The library's own setting would let two programs share the port, and each would get some of the
  // requests. This one only allows taking it again right after a restart.
  server.set_socket_options([](socket_t socket) {
    const int yes = 1;
    setsockopt(socket, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  });
  // Every question holds a thread until it is answered. Some have to be left for other requests.
  server.new_task_queue = [] { return new httplib::ThreadPool(8, Engine::most_waiting + 32); };
  server.set_tcp_nodelay(true);  // words should go out one by one, not in larger packets
  server.set_payload_max_length(largest_request);
  server.set_default_headers({{"Cache-Control", "no-store"}, {"X-Content-Type-Options", "nosniff"}});
  if (!app.empty()) add_app(app);
  add_routes();

  const std::string this_computer = "127.0.0.1";
  if (port == 0) {
    port_ = server.bind_to_any_port(this_computer);
  } else if (server.bind_to_port(this_computer, port)) {
    port_ = port;
  }
  if (port_ <= 0) {
    throw Error(std::format("Port {} can't be used. Maybe Homefire is running already. --port picks another one.", port));
  }
}

Server::~Server() = default;

void Server::add_app(const std::filesystem::path& folder) {
  const httplib::Headers headers = {{"Content-Security-Policy", app_rules}, {"Referrer-Policy", "no-referrer"}};
  if (!http_->server.set_mount_point("/", folder.string(), headers)) {
    throw Error(std::format("The app's files can't be read. They should be in {}.", folder.string()));
  }
}

void Server::add_routes() {
  httplib::Server& server = http_->server;
  server.set_pre_routing_handler([this](const httplib::Request& request, httplib::Response& response) {
    if (is_from_here(request, port_)) return httplib::Server::HandlerResponse::Unhandled;
    reply(response, RequestError(403, "not_allowed", "Homefire only answers its own app and programs on this computer."));
    return httplib::Server::HandlerResponse::Handled;
  });
  server.Get("/health", [this](const httplib::Request&, httplib::Response& response) {
    reply(response, 200, health(engine_.status()));
  });
  add_completions(server, engine_, http_->open_answers);
  add_models(server, engine_, http_->downloader);
  add_chats(server, http_->chats);
  add_dashboard(server, engine_);

  server.set_exception_handler([](const httplib::Request&, httplib::Response& response, std::exception_ptr problem) {
    try {
      std::rethrow_exception(problem);
    } catch (const RequestError& error) {
      reply(response, error);
    } catch (const Error& error) {
      reply(response, RequestError(500, "failed", error.what()));
    } catch (const std::exception& error) {
      reply(response, RequestError(500, "failed", std::format("Something unexpected went wrong: {}", error.what())));
    }
  });
  // For everything the library refuses by itself.
  server.set_error_handler([](const httplib::Request& request, httplib::Response& response) {
    if (!response.body.empty()) return;
    if (response.status == 404 && request.path == "/") {
      reply(response, RequestError(404, "not_found", "The app isn't here, because it isn't built yet. The README says how to do that."));
    } else if (response.status == 404) {
      reply(response, RequestError(404, "not_found", std::format("There is no {} {}.", request.method, request.path)));
    } else if (response.status == 413) {
      reply(response, RequestError(413, "too_large", std::format("The request is too large. At most {} bytes are allowed.", largest_request)));
    } else {
      reply(response, RequestError(response.status, "invalid_request", "This isn't a valid web request."));
    }
  });
}

void Server::run() { http_->server.listen_after_bind(); }

void Server::stop() {
  // The library throws away everything it hasn't sent by then.
  for (int i = 0; i < 100 && http_->open_answers > 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  http_->server.stop();
  http_->downloader.stop();
}

}  // namespace homefire
