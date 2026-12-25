#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace homefire {

// Threads that work on one thing together, so that several processor cores can speed it up.
class Workers {
 public:
  // The thread that asks for something to be done works too, so `count` = 1 starts no other thread.
  explicit Workers(std::size_t count);
  ~Workers();
  Workers(const Workers&) = delete;
  Workers& operator=(const Workers&) = delete;

  std::size_t count() const { return threads_.size() + 1; }

  // Splits the numbers from 0 to `size` into ranges and calls `work(first, end)` for each of them, on all
  // threads at once. Returns when everything is done. `work` must not throw, and must not call this again.
  // If two threads ask at the same time, one of them waits.
  void share(std::size_t size, const std::function<void(std::size_t first, std::size_t end)>& work);

 private:
  void wait_for_work();
  void take_ranges();

  std::mutex one_at_a_time_;
  // What there is to do. Only changes while nobody is inside.
  const std::function<void(std::size_t, std::size_t)>* work_ = nullptr;
  std::size_t size_ = 0;
  std::size_t range_ = 1;

  std::atomic<std::size_t> next_ = 0;    // the first number that nobody has taken yet
  std::atomic<std::uint32_t> round_ = 0;  // odd while there is something to do, even in between
  std::atomic<std::uint32_t> inside_ = 0;  // how many threads are looking at the things above
  std::atomic<bool> stopping_ = false;
  std::vector<std::thread> threads_;
};

// How many threads make sense on this computer.
std::size_t usual_worker_count();

// The workers that do the math. There is one group for the whole program, because all of it shares the same
// processor. Their number can only be changed while nothing is being calculated.
Workers& workers();
void set_worker_count(std::size_t count);

}  // namespace homefire
