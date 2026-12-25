#include "core/workers.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <ctime>
#include <numeric>
#include <set>
#include <thread>
#include <vector>

namespace homefire::test {
namespace {

using namespace std::chrono_literals;

// Counts how often each number was handed out. It should be exactly once.
std::vector<int> visits(Workers& workers, std::size_t size) {
  std::vector<int> count(size);
  workers.share(size, [&](std::size_t first, std::size_t end) {
    for (std::size_t i = first; i < end; ++i) ++count[i];
  });
  return count;
}

class WorkersOfEverySize : public ::testing::TestWithParam<std::size_t> {};

TEST_P(WorkersOfEverySize, DoEverythingExactlyOnce) {
  Workers workers(GetParam());
  EXPECT_EQ(workers.count(), GetParam());
  for (const std::size_t size : {0, 1, 2, 3, 7, 64, 1000, 4099}) {
    EXPECT_EQ(visits(workers, size), std::vector<int>(size, 1)) << size;
  }
}

// Thousands of small pieces right after each other, as in a real model. A thread that comes late must not
// disturb the next piece, and nobody may return before everything is done.
TEST_P(WorkersOfEverySize, AreDoneWhenTheySaySo) {
  Workers workers(GetParam());
  for (std::size_t round = 0; round < 20000; ++round) {
    const std::size_t size = 1 + round % 37;
    ASSERT_EQ(visits(workers, size), std::vector<int>(size, 1)) << "round " << round;
  }
}

INSTANTIATE_TEST_SUITE_P(Threads, WorkersOfEverySize, ::testing::Values(1, 2, 3, 4, 16));

TEST(Workers, AllOfThemHelp) {
  Workers workers(4);
  std::mutex lock;
  std::set<std::thread::id> helpers;
  // Each piece takes long enough for all the others to come.
  workers.share(16, [&](std::size_t, std::size_t) {
    std::this_thread::sleep_for(20ms);
    const std::lock_guard guard(lock);
    helpers.insert(std::this_thread::get_id());
  });
  EXPECT_EQ(helpers.size(), 4u);
  EXPECT_TRUE(helpers.contains(std::this_thread::get_id())) << "the one who asks works too";
}

TEST(Workers, WakeUpAgain) {
  Workers workers(4);
  for (int round = 0; round < 20; ++round) {
    std::this_thread::sleep_for(2ms);  // long enough to fall asleep
    ASSERT_EQ(visits(workers, 100), std::vector<int>(100, 1));
  }
}

TEST(Workers, UseNoTimeWhileThereIsNothingToDo) {
  Workers workers(4);
  visits(workers, 100);
  std::this_thread::sleep_for(20ms);
  const std::clock_t before = std::clock();  // the time all threads of this program have worked
  std::this_thread::sleep_for(300ms);
  EXPECT_LT(static_cast<double>(std::clock() - before) / CLOCKS_PER_SEC, 0.03);
}

TEST(Workers, TakeTurnsIfTwoThreadsAsk) {
  Workers workers(3);
  std::atomic<int> wrong = 0;
  const auto ask = [&](std::size_t size) {
    for (int round = 0; round < 3000; ++round) wrong += visits(workers, size) != std::vector<int>(size, 1);
  };
  std::thread other(ask, 50);
  ask(31);
  other.join();
  EXPECT_EQ(wrong, 0);
}

TEST(Workers, CanBeStoppedAtAnyMoment) {
  for (int round = 0; round < 300; ++round) {
    Workers workers(4);
    if (round % 3 > 0) visits(workers, 10);
    if (round % 3 > 1) std::this_thread::sleep_for(300us);
  }
}

TEST(Workers, ThereIsAtLeastOne) {
  EXPECT_GE(usual_worker_count(), 1u);
  EXPECT_LE(usual_worker_count(), std::max(1u, std::thread::hardware_concurrency()));
}

}  // namespace
}  // namespace homefire::test
