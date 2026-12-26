#pragma once

#include "cpu/math.h"
#include "cpu/weights.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>

// The same math as in cpu/, on the graphics chip of a Mac, through Apple's Metal.
namespace homefire::gpu {

// Whether this computer has a graphics chip that the engine can use.
bool is_available();
std::string device_name();

// Memory that the processor and the graphics chip share, so nothing has to be copied between them. The processor may
// only touch it while no `Work` that uses it is running.
class Memory {
 public:
  Memory() = default;
  explicit Memory(std::size_t bytes);  // all zeros. Throws Error if there isn't enough

  void* data() const;

  struct Buffer;
  const Buffer& buffer() const { return *buffer_; }

 private:
  std::shared_ptr<Buffer> buffer_;
};

// A table of numbers. Its rows are filled up with zeros to whole blocks, because the weights come in blocks too.
class Matrix {
 public:
  Matrix(std::size_t rows, std::size_t columns);
  explicit Matrix(const cpu::Matrix& numbers);

  std::size_t rows() const { return rows_; }
  std::size_t columns() const { return columns_; }
  std::size_t stride() const { return stride_; }  // from one row to the next
  std::span<float> row(std::size_t i) const { return {static_cast<float*>(memory_.data()) + i * stride_, columns_}; }
  const Memory& memory() const { return memory_; }

 private:
  std::size_t rows_, columns_, stride_;
  Memory memory_;
};

// A copy of a table of weights, with the same number of bits.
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

  void run();  // only once. Throws Error if the graphics chip can't finish

 private:
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace homefire::gpu
