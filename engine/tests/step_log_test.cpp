#include "sched/step_log.h"

#include <gtest/gtest.h>

namespace homefire::test {
namespace {

TEST(StepLog, RemembersTheLatestSteps) {
  StepLog log;
  EXPECT_TRUE(log.since(0).empty());
  EXPECT_EQ(log.next_index(), 0u);
  for (std::size_t i = 0; i < StepLog::longest + 50; ++i) log.add({.written = i});
  EXPECT_EQ(log.next_index(), StepLog::longest + 50);

  const auto all = log.since(0);
  ASSERT_EQ(all.size(), StepLog::longest) << "the oldest ones are forgotten";
  for (std::size_t i = 0; i < all.size(); ++i) {
    ASSERT_EQ(all[i].index, i + 50);
    ASSERT_EQ(all[i].written, i + 50);
  }
  ASSERT_EQ(log.since(StepLog::longest + 48).size(), 2u);
  EXPECT_EQ(log.since(StepLog::longest + 48).front().index, StepLog::longest + 48);
  EXPECT_TRUE(log.since(StepLog::longest + 50).empty());
  EXPECT_TRUE(log.since(1'000'000).empty());
}

TEST(Metrics, AreWorkedOutFromTheSteps) {
  std::vector<Step> steps = {
      {.start = 99, .seconds = 50, .read = 32},  // too long ago
      {.start = 99, .seconds = 50, .written = 1, .first_token_seconds = {60}},
      {.start = 100, .seconds = 0.25, .read = 32},
      {.start = 101, .seconds = 0.15, .read = 8, .written = 1, .first_token_seconds = {0.4}},
      {.start = 102, .seconds = 0.2, .read = 10, .written = 1, .first_token_seconds = {0.2}},
      {.start = 103, .seconds = 7},  // the step in which the model ends its answer
  };
  for (int i = 1; i <= 200; ++i) steps.push_back({.start = 104, .seconds = i * 0.001, .written = 1});
  const Metrics metrics = measure(steps, 100);
  EXPECT_DOUBLE_EQ(metrics.prompt_tokens_per_second.value(), 50 / 0.6);
  EXPECT_NEAR(metrics.tokens_per_second.value(), 200 / 20.1, 1e-9);
  EXPECT_DOUBLE_EQ(metrics.token_seconds.value().median, 0.1);
  EXPECT_DOUBLE_EQ(metrics.token_seconds.value().p99, 0.198);
  EXPECT_DOUBLE_EQ(metrics.first_token_seconds.value().median, 0.2);
  EXPECT_DOUBLE_EQ(metrics.first_token_seconds.value().p99, 0.4);
}

TEST(Metrics, AreMissingWithoutSteps) {
  for (const auto& steps : {std::vector<Step>{}, std::vector<Step>{{.start = 1, .seconds = 1, .written = 1}}}) {
    const Metrics metrics = measure(steps, 100);
    EXPECT_FALSE(metrics.tokens_per_second);
    EXPECT_FALSE(metrics.prompt_tokens_per_second);
    EXPECT_FALSE(metrics.token_seconds);
    EXPECT_FALSE(metrics.first_token_seconds);
  }
}

}  // namespace
}  // namespace homefire::test
