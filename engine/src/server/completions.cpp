#include "core/utf8.h"
#include "server/chat_request.h"
#include "server/endpoints.h"

#include <chrono>
#include <ctime>
#include <format>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>

namespace homefire {
namespace {

using Update = Answer::Update;

// While an answer is quiet, this is how often to check whether somebody is still waiting for it.
constexpr std::chrono::milliseconds check_interval{100};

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
  std::size_t dropped_messages = 0;

  // How likely each token was.
  static Reply chances(const std::vector<WrittenToken>& tokens) {
    Reply list = Reply::array();
    for (const WrittenToken& token : tokens) {
      Reply bytes = Reply::array();
      for (const char byte : token.bytes) bytes.push_back(static_cast<unsigned char>(byte));
      list.push_back({{"token", valid_utf8(token.bytes)}, {"logprob", token.log_chance}, {"bytes", bytes}, {"top_logprobs", Reply::array()}});
    }
    return {{"content", list}};
  }

  Reply whole(const std::string& text, const std::vector<WrittenToken>& tokens, const Update& end) const {
    Reply result = {{"id", id}, {"object", "chat.completion"}, {"created", created}, {"model", model}};
    result["choices"] = Reply::array({{{"index", 0},
                                      {"message", {{"role", "assistant"}, {"content", text}}},
                                      {"finish_reason", name_of(end.finish_reason)}}});
    if (!tokens.empty()) result["choices"][0]["logprobs"] = chances(tokens);
    add_numbers(result, end.statistics);
    if (dropped_messages > 0) result["dropped_messages"] = dropped_messages;
    return result;
  }
  Reply first_chunk() const {
    Reply result = chunk({{"role", "assistant"}, {"content", ""}}, nullptr);
    if (dropped_messages > 0) result["dropped_messages"] = dropped_messages;
    return result;
  }

  Reply chunk(Reply choices) const {
    return {{"id", id}, {"object", "chat.completion.chunk"}, {"created", created}, {"model", model}, {"choices", std::move(choices)}};
  }
  Reply chunk(Reply delta, Reply finish_reason) const {
    return chunk(Reply::array({{{"index", 0}, {"delta", std::move(delta)}, {"finish_reason", std::move(finish_reason)}}}));
  }

  static std::string_view name_of(FinishReason reason) { return reason == FinishReason::length ? "length" : "stop"; }

  static void add_numbers(Reply& result, const GenerationStatistics& statistics) {
    result["usage"] = {{"prompt_tokens", statistics.prompt_tokens},
                       {"completion_tokens", statistics.answer_tokens},
                       {"total_tokens", statistics.prompt_tokens + statistics.answer_tokens},
                       {"prompt_tokens_details", {{"cached_tokens", statistics.reused_tokens}}}};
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
    if (sent_so_far == 0) return send(sink, format_.first_chunk());
    const auto update = answer_->next(check_interval);
    if (!update) return sink.is_writable();
    if (update->kind == Update::Kind::text) {
      Reply chunk = format_.chunk({{"content", update->text}}, nullptr);
      if (!update->tokens.empty()) chunk["choices"][0]["logprobs"] = ChatFormat::chances(update->tokens);
      return send(sink, chunk);
    }

    bool sent = false;
    if (update->kind == Update::Kind::finished) {
      sent = send(sink, format_.chunk(Reply::object(), ChatFormat::name_of(update->finish_reason)));
      if (include_usage_) {
        Reply numbers = format_.chunk(Reply::array());
        ChatFormat::add_numbers(numbers, update->statistics);
        sent = sent && send(sink, numbers);
      }
      sent = sent && send_event(sink, "[DONE]");
    } else {
      sent = send(sink, error_content(500, "failed", update->text));
    }
    sink.done();
    return sent;
  }

 private:
  static bool send(httplib::DataSink& sink, const Reply& data) { return send_event(sink, to_text(data)); }

  std::shared_ptr<Answer> answer_;
  ChatFormat format_;
  bool include_usage_;
};

void answer_chat(Engine& engine, std::atomic<int>& open_answers, const httplib::Request& request,
                 httplib::Response& response) {
  ChatRequest chat = read_chat_request(read_body(request));
  const EngineStatus status = engine.status();
  if (status.state != EngineStatus::State::ready) throw RequestError(503, "no_model", why_not_ready(status));
  if (!chat.model.empty() && chat.model != status.model) {
    throw RequestError(404, "model_not_loaded", std::format("This model isn't loaded. The one in use is {}.", status.model));
  }

  const auto answer = engine.ask(status.model, std::move(chat.messages), std::move(chat.options), chat.drop_oldest_messages);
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
    if (update.kind == Update::Kind::failed) throw RequestError(500, "failed", update.text);
  };

  // Waiting for this makes it possible to refuse a question properly, before a stream has begun.
  const auto start = next();
  if (!start) return;
  check(*start);

  const ChatFormat format{.model = status.model, .dropped_messages = start->dropped_messages};
  if (chat.stream) {
    response.set_chunked_content_provider(
        "text/event-stream", [stream = AnswerStream(answer, format, chat.include_usage), hold](
                                 std::size_t sent, httplib::DataSink& sink) { return stream.send_more(sent, sink); });
    return;
  }
  std::string text;
  std::vector<WrittenToken> tokens;
  while (const auto update = next()) {
    check(*update);
    if (update->kind == Update::Kind::finished) {
      reply(response, 200, format.whole(text, tokens, *update));
      return;
    }
    text += update->text;
    tokens.insert(tokens.end(), update->tokens.begin(), update->tokens.end());
  }
}

}  // namespace

void add_completions(httplib::Server& server, Engine& engine, std::atomic<int>& open_answers) {
  server.Post("/v1/chat/completions", [&](const httplib::Request& request, httplib::Response& response) {
    answer_chat(engine, open_answers, request, response);
  });
}

}  // namespace homefire
