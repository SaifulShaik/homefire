#include "cpu/math.h"

#include "core/workers.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace homefire::cpu {

void Matrix::append(const Matrix& other) {
  columns = other.columns;
  rows += other.rows;
  values.insert(values.end(), other.values.begin(), other.values.end());
}

float dot(std::span<const float> a, std::span<const float> b) {
  // Sixteen sums side by side instead of one. That lets the compiler use the processor's vector
  // instructions, and rounding errors stay smaller because each sum takes in fewer numbers.
  constexpr std::size_t lanes = 16;
  std::array<float, lanes> sums{};
  const std::size_t in_lanes = a.size() - a.size() % lanes;
  for (std::size_t i = 0; i < in_lanes; i += lanes) {
    for (std::size_t lane = 0; lane < lanes; ++lane) sums[lane] += a[i + lane] * b[i + lane];
  }
  float sum = 0;
  for (std::size_t i = in_lanes; i < a.size(); ++i) sum += a[i] * b[i];
  for (const float part : sums) sum += part;
  return sum;
}

Matrix multiply(const Matrix& weights, const Matrix& inputs) {
  Matrix outputs(inputs.rows, weights.rows);
  workers().share(weights.rows, [&](std::size_t first, std::size_t end) {
    // Weights in the outer loop: each row of them is used for all inputs while it is still in the cache.
    for (std::size_t column = first; column < end; ++column) {
      const auto weight_row = weights.row(column);
      for (std::size_t row = 0; row < inputs.rows; ++row) {
        outputs.values[row * outputs.columns + column] = dot(weight_row, inputs.row(row));
      }
    }
  });
  return outputs;
}

Matrix rms_norm(const Matrix& inputs, std::span<const float> weights, float epsilon) {
  Matrix outputs(inputs.rows, inputs.columns);
  for (std::size_t row = 0; row < inputs.rows; ++row) {
    const auto in = inputs.row(row);
    const auto out = outputs.row(row);
    const float mean_square = dot(in, in) / static_cast<float>(in.size());
    const float scale = 1.0f / std::sqrt(mean_square + epsilon);
    for (std::size_t i = 0; i < in.size(); ++i) out[i] = in[i] * scale * weights[i];
  }
  return outputs;
}

void softmax(std::span<float> scores) {
  // Only differences between scores matter. Making the largest one 0 keeps e^x from overflowing.
  const float largest = std::ranges::max(scores);
  float sum = 0;
  for (float& score : scores) {
    score = std::exp(score - largest);
    sum += score;
  }
  for (float& score : scores) score /= sum;
}

float silu(float x) { return x / (1.0f + std::exp(-x)); }

}  // namespace homefire::cpu
