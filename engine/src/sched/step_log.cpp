#include "sched/step_log.h"

#include <algorithm>
#include <cmath>

namespace homefire {
namespace {

std::optional<Spread> spread_of(std::vector<double> values) {
  if (values.empty()) return std::nullopt;
  std::ranges::sort(values);
  // The smallest value that at least this share of all values doesn't exceed.
  const auto at = [&](double share) {
    const auto count = static_cast<std::size_t>(std::ceil(share * static_cast<double>(values.size())));
    return values[count - 1];
  };
  return Spread{at(0.5), at(0.99)};
}

// Adds up tokens and the time they took.
struct Speed {
  double tokens = 0;
  double seconds = 0;
  std::optional<double> per_second() const { return seconds > 0 ? std::optional(tokens / seconds) : std::nullopt; }
};

}  // namespace

void StepLog::add(Step step) {
  const std::lock_guard lock(mutex_);
  step.index = next_index_++;
  steps_.push_back(std::move(step));
  if (steps_.size() > longest) steps_.pop_front();
}

std::vector<Step> StepLog::since(std::uint64_t index) const {
  const std::lock_guard lock(mutex_);
  if (index >= next_index_) return {};
  const auto wanted = std::min<std::uint64_t>(next_index_ - index, steps_.size());
  return {steps_.end() - static_cast<std::ptrdiff_t>(wanted), steps_.end()};
}

std::uint64_t StepLog::next_index() const {
  const std::lock_guard lock(mutex_);
  return next_index_;
}

Metrics measure(const std::vector<Step>& steps, double from) {
  Speed reading, writing;
  std::vector<double> token_seconds, first_token_seconds;
  for (const Step& step : steps) {
    if (step.start < from) continue;
    first_token_seconds.insert(first_token_seconds.end(), step.first_token_seconds.begin(), step.first_token_seconds.end());
    if (step.read > 0) {
      reading.tokens += static_cast<double>(step.read);
      reading.seconds += step.seconds;
    } else if (step.written > 0) {
      writing.tokens += static_cast<double>(step.written);
      writing.seconds += step.seconds;
      token_seconds.push_back(step.seconds);
    }
  }
  return {writing.per_second(), reading.per_second(), spread_of(std::move(token_seconds)), spread_of(std::move(first_token_seconds))};
}

}  // namespace homefire
