#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace homefire::cpu {

// A table of numbers, stored one row after the other.
struct Matrix {
  Matrix() = default;
  Matrix(std::size_t row_count, std::size_t column_count)
      : rows(row_count), columns(column_count), values(row_count * column_count) {}

  std::span<float> row(std::size_t i) { return std::span(values).subspan(i * columns, columns); }
  std::span<const float> row(std::size_t i) const { return std::span(values).subspan(i * columns, columns); }

  // Adds the rows of another matrix below these. An empty matrix takes on the other one's width.
  void append(const Matrix& other);

  std::size_t rows = 0;
  std::size_t columns = 0;
  std::vector<float> values;
};

// The sum of a[i] * b[i].
float dot(std::span<const float> a, std::span<const float> b);

// Applies a layer of weights to every row of the inputs. Each output number is the dot product of one
// row of weights with the input row.
Matrix multiply(const Matrix& weights, const Matrix& inputs);

// Scales every row so that its numbers have an average size of 1, and then each column by its own weight.
Matrix rms_norm(const Matrix& inputs, std::span<const float> weights, float epsilon);

// Turns scores into shares: all are positive, they add up to 1, and a higher score gets a larger share.
void softmax(std::span<float> scores);

// Multiplies every number by the activation function of its gate. This function (SiLU) is close to x for large
// x, close to 0 for very negative x, and smooth in between.
void multiply_by_silu(std::span<float> numbers, std::span<const float> gates);

}  // namespace homefire::cpu
