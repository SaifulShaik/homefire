#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <vector>

namespace homefire {

// One step of the engine. For each answer it is working on, it read a part of the question or wrote a token. The
// step that reads the last part also writes the first token.
struct Step {
  std::uint64_t index = 0;
  double start = 0;  // seconds since the start of 1970
  double seconds = 0;
  std::size_t read = 0;  // tokens
  std::size_t written = 0;
  std::size_t running = 0;  // answers that are being written
  std::size_t waiting = 0;  // answers that wait for their turn
  std::vector<double> first_token_seconds = {};  // for each answer that began: how long after its question
};

// Remembers the latest steps. The engine adds them, and other threads look at them.
class StepLog {
 public:
  static constexpr std::size_t longest = 10'000;

  // Gives the step the next index.
  void add(Step step);

  // The steps from this index on, as far as they are still remembered.
  std::vector<Step> since(std::uint64_t index) const;

  std::uint64_t next_index() const;

 private:
  mutable std::mutex mutex_;
  std::deque<Step> steps_;
  std::uint64_t next_index_ = 0;
};

struct Spread {
  double median = 0;
  double p99 = 0;  // 99% of the values are at most this large
};

// How the engine is doing. Everything is left out that can't be worked out from the steps.
struct Metrics {
  std::optional<double> tokens_per_second;         // while writing
  std::optional<double> prompt_tokens_per_second;  // while reading
  std::optional<Spread> token_seconds;
  std::optional<Spread> first_token_seconds;
};

// Works them out from the steps that began at this time or later.
Metrics measure(const std::vector<Step>& steps, double from);

}  // namespace homefire
