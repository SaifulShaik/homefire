#pragma once

#include "core/pages.h"
#include "cpu/math.h"

#include <cstdint>
#include <span>
#include <vector>

namespace homefire::cpu {

// How many bits the engine keeps of each weight. Fewer bits need less memory and are read faster, but the
// answers get a little less exact.
enum class Precision { float32 = 32, eight_bit = 8, four_bit = 4 };

// The one that models are loaded with, unless something else is asked for.
Precision usual_precision();
void set_usual_precision(Precision precision);

// The embeddings, which also score every next token in the smaller models, suffer most from 4 bits. So they get 8.
constexpr Precision embeddings_precision(Precision layers) {
  return layers == Precision::four_bit ? Precision::eight_bit : layers;
}

// How many bytes a table of weights takes up.
std::uint64_t weights_size(std::uint64_t rows, std::uint64_t columns, Precision precision);

// A table of weights that inputs get multiplied with.
//
// With 8 or 4 bits, each row is cut into blocks of 32 numbers. A block has one scale, and its numbers are small
// whole numbers that say how many times the scale they are.
class Weights {
 public:
  Weights() = default;
  explicit Weights(Matrix numbers, Precision precision = Precision::float32);

  std::size_t rows() const { return rows_; }
  std::size_t columns() const { return columns_; }
  std::uint64_t size() const { return weights_size(rows_, columns_, precision_); }

  // How they are stored, for the graphics chip. `numbers` is only filled with 32 bits, the others only with fewer.
  Precision precision() const { return precision_; }
  const Matrix& numbers() const { return numbers_; }
  std::span<const std::int8_t> values() const { return values_; }
  std::span<const float> scales() const { return scales_; }

  // Writes out one row as ordinary numbers.
  void copy_row(std::size_t row, std::span<float> to) const;

 private:
  friend Matrix multiply(const Weights& weights, const Matrix& inputs);

  std::size_t rows_ = 0;
  std::size_t columns_ = 0;
  std::size_t blocks_ = 0;  // in each row
  Precision precision_ = Precision::float32;
  Matrix numbers_;  // only used for float32
  // Whole pages, so that the graphics chip can use the same ones.
  PageVector<std::int8_t> values_;
  PageVector<float> scales_;
};

// Applies a layer of weights to every row of the inputs, like the version for a Matrix.
Matrix multiply(const Weights& weights, const Matrix& inputs);

}  // namespace homefire::cpu
