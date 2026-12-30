#pragma once

#include "cpu/math.h"
#include "cpu/weights.h"
#include "gpu/runner.h"
#include "kv/cache.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

// The same math as in cpu/, on the graphics chip of a Mac, through Apple's Metal.
namespace homefire::gpu {

// Memory that the processor and the graphics chip share, so nothing has to be copied between them. The processor may
// only touch it while no `Work` that uses it is running.
class Memory {
 public:
  Memory() = default;
  explicit Memory(std::size_t bytes);  // all zeros. Throws Error if there isn't enough

  // Memory that the processor has already: whole pages, like those of a PageVector. It has to stay alive.
  static Memory around(const void* pages, std::size_t bytes);

  void* data() const;

  struct Buffer;
  const Buffer& buffer() const { return *buffer_; }

 private:
  explicit Memory(std::shared_ptr<Buffer> buffer) : buffer_(std::move(buffer)) {}
  std::shared_ptr<Buffer> buffer_;
};

// A table of numbers. Its rows are filled up with zeros to whole blocks, because the weights come in blocks too. There
// is also room for more rows, up to a multiple of 8, because the fast way to multiply always does that many.
class Matrix {
 public:
  Matrix(std::size_t rows, std::size_t columns);
  explicit Matrix(const cpu::Matrix& numbers);

  std::size_t rows() const { return rows_; }
  std::size_t columns() const { return columns_; }
  std::size_t stride() const { return stride_; }  // from one row to the next
  std::span<float> row(std::size_t i) const { return {static_cast<float*>(memory_.data()) + i * stride_, columns_}; }
  const Memory& memory() const { return memory_; }
  Matrix first(std::size_t rows) const;  // only some of its rows. They stay the same numbers
  cpu::Matrix copy() const;

 private:
  std::size_t rows_, columns_, stride_;
  Memory memory_;
};

// How the numbers of a query, a key and a value are split between attention heads.
struct HeadCounts {
  std::uint32_t heads, key_value_heads, size;
};

// Where new tokens of one or more texts belong in their caches.
class Places {
 public:
  explicit Places(std::span<const TextPart> parts);

 private:
  friend class Work;
  std::size_t numbers_in_layer_ = 0;
  Memory rows_, addresses_;
  std::vector<Memory> blocks_;
};

// The weights of the processor's version, with the same number of bits. With 8 and 4 bits both use the same memory,
// so the other one has to stay alive. With 32 bits this is a copy.
class Weights {
 public:
  explicit Weights(const cpu::Weights& weights);

  std::size_t rows() const { return rows_; }
  std::size_t columns() const { return columns_; }

 private:
  friend class Work;
  std::size_t rows_, columns_;
  cpu::Precision precision_;
  Memory values_, scales_;
};

// A list of operations. `run` does them one after the other and waits for the end. Starting the graphics chip takes
// a while, so as much as possible should be in one list. Everything in it has to stay alive until then.
class Work {
 public:
  Work();
  ~Work();
  Work(const Work&) = delete;
  Work& operator=(const Work&) = delete;

  // Each of them does the same as its namesake in cpu/math.h. Results never depend on how many rows there are.
  void multiply(const Weights& weights, const Matrix& inputs, const Matrix& outputs);
  void rms_norm(const Matrix& inputs, const Matrix& weights, float epsilon, const Matrix& outputs);
  void multiply_by_silu(const Matrix& numbers, const Matrix& gates);
  void add(const Matrix& sum, const Matrix& other);

  // The parts of attention: rotate every head's query or key, write keys and values into the caches, and let each
  // token gather information from the tokens before it.
  void rotate(const Matrix& numbers, const Matrix& cosines, const Matrix& sines);
  void remember(const Matrix& keys, const Matrix& values, const Places& places, std::size_t layer);
  void attend(const Matrix& queries, const Places& places, std::size_t layer, HeadCounts heads, const Matrix& mixed);

  void run();  // only once. Throws Error if the graphics chip can't finish

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace homefire::gpu
