#include "server/endpoints.h"

#include <chrono>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace homefire {
namespace {

constexpr double seconds_to_look_back = 60;
constexpr std::chrono::milliseconds step_interval{100};
constexpr int quiet_intervals = 10;  // after this many without a step, a sign of life is sent

Reply number(const std::optional<double>& value) { return value ? Reply(*value) : Reply(nullptr); }

Reply numbers(const std::optional<Spread>& spread) {
  if (!spread) return nullptr;
  return {{"median", spread->median}, {"p99", spread->p99}};
}

Reply metrics(const Engine& engine) {
  const auto now = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
  const Metrics latest = measure(engine.steps().since(0), now - seconds_to_look_back);
  const EngineStatus status = engine.status();
  return {{"running", status.running},
          {"waiting", status.waiting},
          {"gpu", status.gpu.empty() ? Reply(nullptr) : Reply(status.gpu)},
          {"cache_blocks", {{"used", status.cache_used}, {"kept", status.cache_kept}, {"total", status.cache_total}}},
          {"tokens_per_second", number(latest.tokens_per_second)},
          {"prompt_tokens_per_second", number(latest.prompt_tokens_per_second)},
          {"token_seconds", numbers(latest.token_seconds)},
          {"first_token_seconds", numbers(latest.first_token_seconds)}};
}

// Sends the engine's steps to one reader. The steps wait in the engine's log and not here, so a slow reader
// takes up no memory. It just misses some.
class StepStream {
 public:
  explicit StepStream(const Engine& engine) : steps_(engine.steps()), next_(steps_.next_index()) {}

  // Returns false once nobody is listening any more.
  bool send_more(httplib::DataSink& sink) {
    const std::vector<Step> latest = steps_.since(next_);
    for (const Step& step : latest) {
      const Reply event = {{"index", step.index},     {"start", step.start},     {"seconds", step.seconds},
                           {"read", step.read},       {"written", step.written}, {"running", step.running},
                           {"waiting", step.waiting}};
      if (!send_event(sink, to_text(event))) return false;
      next_ = step.index + 1;
    }
    quiet_ = latest.empty() ? quiet_ + 1 : 0;
    std::this_thread::sleep_for(step_interval);
    if (quiet_ < quiet_intervals) return sink.is_writable();
    quiet_ = 0;
    return sink.write(":\n\n", 3);
  }

 private:
  const StepLog& steps_;
  std::uint64_t next_;
  int quiet_ = 0;
};

}  // namespace

void add_dashboard(httplib::Server& server, Engine& engine) {
  server.Get("/metrics", [&](const httplib::Request&, httplib::Response& response) {
    reply(response, 200, metrics(engine));
  });
  server.Get("/api/cache", [&](const httplib::Request&, httplib::Response& response) {
    Reply blocks = Reply::array();
    for (const auto& [slot, owner, kept] : engine.cache_map()) blocks.push_back({slot, owner, kept});
    reply(response, 200, {{"total", engine.status().cache_total}, {"block_tokens", cache_block}, {"blocks", blocks}});
  });
  server.Get("/api/steps", [&](const httplib::Request&, httplib::Response& response) {
    response.set_chunked_content_provider(
        "text/event-stream",
        [stream = StepStream(engine)](std::size_t, httplib::DataSink& sink) mutable { return stream.send_more(sink); });
  });
}

}  // namespace homefire
