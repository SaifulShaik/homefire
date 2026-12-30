#pragma once

#include <cstddef>
#include <cstdlib>
#include <new>
#include <vector>

namespace homefire {

constexpr std::size_t page_size = 16384;  // the largest that any of our processors use

// Gives a vector whole pages of memory. The graphics chip can then use it directly, without a copy.
template <typename T>
struct PageAllocator {
  using value_type = T;
  PageAllocator() = default;
  template <typename Other>
  PageAllocator(const PageAllocator<Other>&) {}

  T* allocate(std::size_t count) {
    void* const memory = std::aligned_alloc(page_size, (count * sizeof(T) + page_size - 1) / page_size * page_size);
    if (!memory) throw std::bad_alloc();
    return static_cast<T*>(memory);
  }
  void deallocate(T* memory, std::size_t) { std::free(memory); }
  bool operator==(const PageAllocator&) const = default;
};

template <typename T>
using PageVector = std::vector<T, PageAllocator<T>>;

}  // namespace homefire
