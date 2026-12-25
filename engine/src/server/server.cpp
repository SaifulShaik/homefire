#include "server/server.h"

#include "core/error.h"
#include "core/version.h"
#include "loader/catalog.h"
#include "server/chat_request.h"

#include <httplib.h>
#include <nlohmann/json.hpp>
#include <sys/socket.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <ctime>
#include <exception>
#include <format>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace homefire {
namespace {

using json = nlohmann::ordered_json;  // keeps the order in which docs/api.md shows the fields
using Update = Answer::Update;

constexpr std::size_t largest_request = 1'000'000;

// While an answer is quiet, this is how often to check whether somebody is still waiting for it.
constexpr std::chrono::milliseconds check_interval{100};

json error_content(int status, std::string_view code, std::string_view message) {
  const bool can_be_repeated = status == 429 || status >= 500;
  return {{"error",
           {{"type", can_be_repeated ? "server_error" : "invalid_request_error"},
            {"code", code},
            {"message", message}}}};
}

// Names and messages can contain anything. What isn't valid text is replaced, because an exception in the
// middle of a stream would end the whole program.
std::string to_text(const json& data) { return data.dump(-1, ' ', false, json::error_handler_t::replace); }

void reply(httplib::Response& response, int status, const json& content) {
  response.status = status;
  response.set_content(to_text(content), "application/json");
}

void reply(httplib::Response& response, const RequestError& error) {
  reply(response, error.status, error_content(error.status, error.code, error.what()));
}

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

std::string why_not_ready(const EngineStatus& status) {
  switch (status.state) {
    case EngineStatus::State::loading: return std::format("{} is still loading. Try again in a moment.", status.model);
    case EngineStatus::State::failed: return std::format("{} couldn't be loaded. {}", status.model, status.problem);
    default: return "No model is loaded.";
  }
}

// Puts the answer to one question into the OpenAI format.
struct ChatFormat {
  std::string id = std::format("chatcmpl-{:08x}{:08x}", std::random_device()(), std::random_device()());
  std::time_t created = std::time(nullptr);
  std::string model;

  json whole(const std::string& text, const Update& end) const {
    json result = {{"id", id}, {"object", "chat.completion"}, {"created", created}, {"model", model}};
    result["choices"] = json::array({{{"index", 0},
                                      {"message", {{"role", "assistant"}, {"content", text}}},
                                      {"finish_reason", name_of(end.finish_reason)}}});
    add_numbers(result, end.statistics);
    return result;
  }

  json chunk(json choices) const {
    return {{"id", id}, {"object", "chat.completion.chunk"}, {"created", created}, {"model", model}, {"choices", std::move(choices)}};
  }
  json chunk(json delta, json finish_reason) const {
    return chunk(json::array({{{"index", 0}, {"delta", std::move(delta)}, {"finish_reason", std::move(finish_reason)}}}));
  }

  static std::string_view name_of(FinishReason reason) { return reason == FinishReason::length ? "length" : "stop"; }

  static void add_numbers(json& result, const GenerationStatistics& statistics) {
    result["usage"] = {{"prompt_tokens", statistics.prompt_tokens},
                       {"completion_tokens", statistics.answer_tokens},
                       {"total_tokens", statistics.prompt_tokens + statistics.answer_tokens}};
    result["timings"] = {{"first_token_seconds", statistics.seconds_to_first_token},
                         {"tokens_per_second", statistics.tokens_per_second}};
  }
};

// Sends an answer piece by piece while it is being written.
class AnswerStream {
 public:
  AnswerStream(std::shared_ptr<Answer> answer, ChatFormat format, bool include_usage)
      : answer_(std::move(answer)), format_(std::move(format)), include_usage_(include_usage) {}

  // Sends what is new. Returns false once nobody is listening any more.
  bool send_more(std::size_t sent_so_far, httplib::DataSink& sink) const {
    if (sent_so_far == 0) return send(sink, format_.chunk({{"role", "assistant"}, {"content", ""}}, nullptr));
    const auto update = answer_->next(check_interval);
    if (!update) return sink.is_writable();
    if (update->kind == Update::Kind::text) return send(sink, format_.chunk({{"content", update->text}}, nullptr));

    bool sent = false;
    if (update->kind == Update::Kind::finished) {
      sent = send(sink, format_.chunk(json::object(), ChatFormat::name_of(update->finish_reason)));
      if (include_usage_) {
        json numbers = format_.chunk(json::array());
        ChatFormat::add_numbers(numbers, update->statistics);
        sent = sent && send(sink, numbers);
      }
      sent = sent && send_line(sink, "[DONE]");
    } else {
      sent = send(sink, error_content(500, "engine_failed", update->text));
    }
    sink.done();
    return sent;
  }

 private:
  static bool send_line(httplib::DataSink& sink, std::string_view data) {
    const std::string event = std::format("data: {}\n\n", data);
    return sink.write(event.data(), event.size());
  }
  static bool send(httplib::DataSink& sink, const json& data) { return send_line(sink, to_text(data)); }

  std::shared_ptr<Answer> answer_;
  ChatFormat format_;
  bool include_usage_;
};

void answer_chat(Engine& engine, std::atomic<int>& open_answers, const httplib::Request& request,
                 httplib::Response& response) {
  if (!request.get_header_value("Content-Type").starts_with("application/json")) {
    throw RequestError(415, "not_json", "The Content-Type header has to be application/json.");
  }
  ChatRequest chat = parse_chat_request(request.body);
  const EngineStatus status = engine.status();
  if (status.state != EngineStatus::State::ready) throw RequestError(503, "no_model", why_not_ready(status));
  if (!chat.model.empty() && chat.model != status.model) {
    throw RequestError(404, "model_not_loaded", std::format("This model isn't loaded. The one in use is {}.", status.model));
  }

  const auto answer = engine.ask(status.model, std::move(chat.messages), std::move(chat.options));
  if (!answer) {
    response.set_header("Retry-After", "1");
    throw RequestError(429, "busy", "Too many questions are waiting already. Try again in a moment.");
  }
  // Cancels the answer as soon as nobody holds this any more, for whatever reason. After the end of the
  // answer that does nothing.
  ++open_answers;
  const std::shared_ptr<void> hold(nullptr, [&engine, &open_answers, answer](void*) {
    engine.cancel(*answer);
    --open_answers;
  });

  // The next piece of news, or nothing if the client has left.
  const auto next = [&]() -> std::optional<Update> {
    while (!request.is_connection_closed()) {
      if (auto update = answer->next(check_interval)) return update;
    }
    return std::nullopt;
  };
  const auto check = [](const Update& update) {
    if (update.kind == Update::Kind::too_long) throw RequestError(400, "too_long", update.text);
    if (update.kind == Update::Kind::refused) throw RequestError(400, "invalid_request", update.text);
    if (update.kind == Update::Kind::failed) throw RequestError(500, "engine_failed", update.text);
  };

  // Waiting for this makes it possible to refuse a question properly, before a stream has begun.
  const auto start = next();
  if (!start) return;
  check(*start);

  const ChatFormat format{.model = status.model};
  if (chat.stream) {
    response.set_chunked_content_provider(
        "text/event-stream", [stream = AnswerStream(answer, format, chat.include_usage), hold](
                                 std::size_t sent, httplib::DataSink& sink) { return stream.send_more(sent, sink); });
    return;
  }
  std::string text;
  while (const auto update = next()) {
    check(*update);
    if (update->kind == Update::Kind::finished) {
      reply(response, 200, format.whole(text, *update));
      return;
    }
    text += update->text;
  }
}

json health(const EngineStatus& status) {
  const auto name = [&] {
    switch (status.state) {
      case EngineStatus::State::no_model: return "no_model";
      case EngineStatus::State::loading: return "loading";
      case EngineStatus::State::ready: return "ready";
      case EngineStatus::State::failed: return "failed";
    }
    return "failed";
  };
  json result = {{"status", name()}, {"model", nullptr}, {"version", version()}};
  if (!status.model.empty()) result["model"] = status.model;
  if (!status.problem.empty()) result["message"] = status.problem;
  return result;
}

json models(const EngineStatus& status) {
  const std::string in_use = status.state == EngineStatus::State::ready ? status.model : "";
  std::vector<std::string> names = installed_models();
  // A model can also be loaded from a folder of its own.
  if (!in_use.empty() && std::ranges::find(names, in_use) == names.end()) names.push_back(in_use);
  json list = json::array();
  for (const std::string& name : names) list.push_back({{"id", name}, {"object", "model"}, {"loaded", name == in_use}});
  return {{"object", "list"}, {"data", list}};
}

}  // namespace

struct Server::Http {
  std::atomic<int> open_answers = 0;
  httplib::Server server;
};

Server::Server(Engine& engine, int port) : engine_(engine), http_(std::make_unique<Http>()) {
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
  server.Get("/v1/models", [this](const httplib::Request&, httplib::Response& response) {
    reply(response, 200, models(engine_.status()));
  });
  server.Post("/v1/chat/completions", [this](const httplib::Request& request, httplib::Response& response) {
    answer_chat(engine_, http_->open_answers, request, response);
  });

  server.set_exception_handler([](const httplib::Request&, httplib::Response& response, std::exception_ptr problem) {
    try {
      std::rethrow_exception(problem);
    } catch (const RequestError& error) {
      reply(response, error);
    } catch (const std::exception& error) {
      reply(response, RequestError(500, "engine_failed", std::format("Something unexpected went wrong: {}", error.what())));
    }
  });
  // For everything the library refuses by itself.
  server.set_error_handler([](const httplib::Request& request, httplib::Response& response) {
    if (!response.body.empty()) return;
    if (response.status == 404) {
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
}

}  // namespace homefire
