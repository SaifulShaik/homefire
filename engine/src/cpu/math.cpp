#include "cpu/math.h"

#include "core/workers.h"
#include "cpu/instructions.h"

#include <algorithm>
#include <cmath>

namespace homefire::cpu {

void Matrix::append(const Matrix& other) {
  columns = other.columns;
  rows += other.rows;
  values.insert(values.end(), other.values.begin(), other.values.end());
}

float dot(std::span<const float> a, std::span<const float> b) {
  float result = 0;
  instructions().dots({a.data(), 1, a.size()}, {b.data(), 1, b.size()}, a.size(), &result, 1);
  return result;
}

Matrix multiply(const Matrix& weights, const Matrix& inputs) {
  Matrix outputs(inputs.rows, weights.rows);
  // Four rows at a time are fastest, so no piece of work should have fewer without need.
  constexpr std::size_t together = 4;
  workers().share((weights.rows + together - 1) / together, [&](std::size_t first, std::size_t end) {
    first *= together;
    end = std::min(end * together, weights.rows);
    instructions().dots({weights.row(first).data(), end - first, weights.columns},
                        {inputs.values.data(), inputs.rows, inputs.columns}, weights.columns,
                        &outputs.values[first], outputs.columns);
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

void softmax(std::span<float> scores) { instructions().softmax(scores.data(), scores.size()); }

void multiply_by_silu(std::span<float> numbers, std::span<const float> gates) {
  instructions().multiply_by_silu(numbers.data(), gates.data(), numbers.size());
}

}  // namespace homefire::cpu
