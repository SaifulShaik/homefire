// The numbers for the dashboard, asked for through the server.

#include "support/server.h"

#include <future>

namespace homefire::test {
namespace {

TEST_F(ServerTest, ShowsEveryStepOnTheDashboard) {
  RunningServer running;
  running.load(tiny);
  auto client = running.client();
  json metrics = json::parse(client.Get("/metrics")->body);
  EXPECT_GT(metrics["cache_blocks"]["total"], 0);
  EXPECT_EQ(metrics["cache_blocks"]["used"], 0);
  metrics.erase("cache_blocks");
  EXPECT_EQ(metrics, json({{"gpu", running.engine.status().gpu.empty() ? json(nullptr) : json(gpu::device_name())}, {"running", 0}, {"waiting", 0}, {"tokens_per_second", nullptr}, {"prompt_tokens_per_second", nullptr},
                           {"token_seconds", nullptr}, {"first_token_seconds", nullptr}}));

  std::string stream;
  std::promise<void> alive;
  auto reader = std::async(std::launch::async, [&] {
    running.client().Get("/api/steps", [&](const char* data, std::size_t size) {
      if (stream.empty()) alive.set_value();  // the first sign of life comes after a second
      stream.append(data, size);
      // Waits for what comes after the last step. That should be a sign of life, and not the same step again.
      const auto end = stream.find("\n\n", stream.find("\"index\":9,"));
      return end == std::string::npos || end + 2 == stream.size();
    });
  });
  ASSERT_EQ(alive.get_future().wait_for(5s), std::future_status::ready);

  // At least ten steps: two or more to read the question, and eight to write the rest of the answer.
  const json question = {{"messages", {{{"role", "user"}, {"content", "is 42"}}}}, {"temperature", 0}, {"max_tokens", 8}};
  const json usage = json::parse(client.Post("/v1/chat/completions", question.dump(), json_type)->body)["usage"];
  const std::vector<Step> steps = running.engine.steps().since(0);
  std::size_t read = 0, written = 0;
  for (std::size_t i = 0; i < steps.size(); ++i) {
    EXPECT_EQ(steps[i].index, i);
    EXPECT_EQ(steps[i].running, 1u);
    EXPECT_GT(steps[i].seconds, 0);
    read += steps[i].read;
    written += steps[i].written;
  }
  EXPECT_EQ(read, usage["prompt_tokens"]);
  EXPECT_EQ(written, usage["completion_tokens"]);
  ASSERT_EQ(steps.size(), 10u);
  reader.get();
  EXPECT_TRUE(stream.starts_with(":\n\n"));
  std::size_t events = 0;
  for (std::size_t at = stream.find("data: "); at != std::string::npos; at = stream.find("data: ", at + 1)) {
    const json event = json::parse(stream.substr(at + 6, stream.find("\n\n", at) - at - 6));
    ASSERT_LT(events, steps.size()) << "a step was sent twice";
    EXPECT_EQ(event["index"], events);
    EXPECT_EQ(event["read"], steps[events].read);
    EXPECT_EQ(event["written"], steps[events].written);
    EXPECT_EQ(event["seconds"], steps[events].seconds);
    ++events;
  }
  EXPECT_EQ(events, steps.size());

  metrics = json::parse(client.Get("/metrics")->body);
  EXPECT_GT(metrics["tokens_per_second"], 0);
  EXPECT_GT(metrics["prompt_tokens_per_second"], 0);
  EXPECT_LE(metrics["token_seconds"]["median"], metrics["token_seconds"]["p99"]);
  EXPECT_GT(metrics["first_token_seconds"]["median"], 0);
}

}  // namespace
}  // namespace homefire::test
