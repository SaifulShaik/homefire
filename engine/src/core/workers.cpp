#include "core/workers.h"

#include <algorithm>
#include <chrono>
#include <memory>

#ifdef __APPLE__
#include <sys/sysctl.h>
#endif

namespace homefire {
namespace {

// A model hands out hundreds of small pieces of work for every token. Waking a sleeping thread takes about as
// long as one of them, so threads stay awake for a moment in case there is more. After that they sleep, and
// use no energy while nobody is asking anything.
constexpr auto time_awake = std::chrono::microseconds(200);

std::unique_ptr<Workers>& the_workers() {
  static auto group = std::make_unique<Workers>(usual_worker_count());
  return group;
}

}  // namespace

Workers::Workers(std::size_t count) {
  for (std::size_t i = 1; i < count; ++i) threads_.emplace_back([this] { wait_for_work(); });
}

Workers::~Workers() {
  stopping_ = true;
  round_ += 2;  // it stays even: there is nothing to do, but everybody has to look
  round_.notify_all();
  for (std::thread& thread : threads_) thread.join();
}

void Workers::share(std::size_t size, const std::function<void(std::size_t, std::size_t)>& work) {
  if (threads_.empty() || size < 2) return work(0, size);
  const std::lock_guard lock(one_at_a_time_);
  work_ = &work;
  size_ = size;
  // Not simply one range for each thread: some cores are slower than others, or busy with other programs.
  // With smaller ranges, the faster ones take over what is left.
  range_ = std::max<std::size_t>(1, size / (count() * 4));
  next_ = 0;
  ++round_;
  round_.notify_all();
  take_ranges();
  // Everything is taken, but others may still be working. Whoever hasn't come yet won't come any more, so
  // nobody has to wait for a thread that is still asleep.
  ++round_;
  while (inside_ > 0) std::this_thread::yield();
}

void Workers::take_ranges() {
  while (true) {
    const std::size_t first = next_.fetch_add(range_);
    if (first >= size_) return;
    (*work_)(first, std::min(size_, first + range_));
  }
}

void Workers::wait_for_work() {
  using Clock = std::chrono::steady_clock;
  std::uint32_t seen = 0;
  while (true) {
    const auto sleepy = Clock::now() + time_awake;
    while (round_ == seen) {
      // Asked every time, because `seen` below may already be the round that said to stop.
      if (stopping_) return;
      if (Clock::now() < sleepy) {
        std::this_thread::yield();
      } else {
        round_.wait(seen);
      }
    }
    // First come in, then look whether there is still something to do. `share` does the same the other way
    // round: it first ends the round, then looks whether somebody is inside. So one always sees the other.
    ++inside_;
    seen = round_;
    if (seen % 2 == 1) take_ranges();
    --inside_;
  }
}

std::size_t usual_worker_count() {
#ifdef __APPLE__
  // Only the fast cores. With the slow ones too, questions are read faster, but answers are written more slowly,
  // because the fast ones have to wait at the end of every piece of work (docs/results.md has the numbers).
  // And the browser needs a core as well.
  int fast_cores = 0;
  std::size_t size = sizeof(fast_cores);
  if (sysctlbyname("hw.perflevel0.physicalcpu", &fast_cores, &size, nullptr, 0) == 0 && fast_cores > 0) {
    return static_cast<std::size_t>(fast_cores);
  }
#endif
  // Most other processors run two threads on each core, and the second one adds little to math like this.
  return std::max(1u, std::thread::hardware_concurrency() / 2);
}

Workers& workers() { return *the_workers(); }

void set_worker_count(std::size_t count) {
  if (count != workers().count()) the_workers() = std::make_unique<Workers>(count);
}

}  // namespace homefire
