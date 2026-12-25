#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <utility>

namespace homefire {

// Hands things from one thread to another, in order.
template <typename T>
class Queue {
 public:
  void push(T item) {
    {
      const std::lock_guard lock(mutex_);
      items_.push_back(std::move(item));
    }
    arrived_.notify_one();
  }

  // Takes the next thing. If there is none yet, waits for a while and then returns nothing.
  std::optional<T> pop(std::chrono::milliseconds longest) {
    std::unique_lock lock(mutex_);
    if (!arrived_.wait_for(lock, longest, [&] { return !items_.empty(); })) return std::nullopt;
    std::optional<T> item(std::move(items_.front()));
    items_.pop_front();
    return item;
  }

 private:
  std::mutex mutex_;
  std::condition_variable arrived_;
  std::deque<T> items_;
};

}  // namespace homefire
