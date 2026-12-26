#include "cpu/weights.h"

#include "core/workers.h"
#include "cpu/instructions.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>

namespace homefire::cpu {
namespace {

using Block = std::array<float, block_length>;

std::size_t blocks_in(std::size_t columns) { return (columns + block_length - 1) / block_length; }

// The numbers of one block. The last one of a row is filled up with zeros.
Block block_of(std::span<const float> row, std::size_t block) {
  Block numbers{};
  const auto part = row.subspan(block * block_length, std::min(block_length, row.size() - block * block_length));
  std::ranges::copy(part, numbers.begin());
  return numbers;
}

// Adding this number leaves no room for anything behind the point, so the processor rounds. The whole number then
// is in the lowest bits. This is a lot faster than the usual functions, because compilers can do it for many numbers
// at once on every processor.
constexpr float rounder = 3 << 22;
std::int32_t rounded(float number) {
  return std::bit_cast<std::int32_t>(number + rounder) - std::bit_cast<std::int32_t>(rounder);
}

// Turns a block into whole numbers from -127 to 127 and returns their scale.
float pack_eight_bit(const Block& numbers, std::int8_t* to) {
  // Without their sign, floats are in the same order as their bits read as whole numbers. Infinity and "not a
  // number" come last there, so they can't get lost.
  std::uint32_t bits = 0;
  for (const float number : numbers) bits = std::max(bits, std::bit_cast<std::uint32_t>(number) & 0x7fffffffu);
  const float largest = std::bit_cast<float>(bits);
  std::fill_n(to, block_length, std::int8_t{0});
  // Zero times this is still not a number. So a broken calculation stays visible.
  if (!std::isfinite(largest)) return std::numeric_limits<float>::quiet_NaN();
  if (largest < 1e-30f) return 0;  // 127 / largest could be infinite
  const float times = 127.0f / largest;
  for (std::size_t i = 0; i < block_length; ++i) to[i] = static_cast<std::int8_t>(rounded(numbers[i] * times));
  return largest / 127.0f;
}

// Turns a block into whole numbers from -8 to 7, two in each byte, and returns their scale. With so few
// steps, it pays to try some scales and keep the one with the smallest error.
float pack_four_bit(const Block& numbers, std::int8_t* to) {
  float extreme = 0;
  for (const float number : numbers) {
    if (std::abs(number) > std::abs(extreme)) extreme = number;
  }
  std::fill_n(to, block_length / 2, std::int8_t{0});
  if (std::abs(extreme) < 1e-30f) return 0;

  std::array<std::int32_t, block_length> best{};
  float best_scale = 0, best_gain = -1;
  for (int attempt = 0; attempt <= 16; ++attempt) {
    // There is one more step below zero than above it, so the largest number goes to that side.
    const float times = -(6.4f + 0.2f * static_cast<float>(attempt)) / extreme;
    std::array<std::int32_t, block_length> whole;
    float product = 0, square = 0;
    for (std::size_t i = 0; i < block_length; ++i) {
      whole[i] = std::clamp(rounded(numbers[i] * times), -8, 7);
      product += numbers[i] * static_cast<float>(whole[i]);
      square += static_cast<float>(whole[i] * whole[i]);
    }
    // For given whole numbers, product / square is the best scale. It takes this much off the squared error.
    const float gain = product * product / square;
    if (gain > best_gain) {
      best = whole;
      best_scale = product / square;
      best_gain = gain;
    }
  }
  constexpr std::size_t half = block_length / 2;
  for (std::size_t i = 0; i < half; ++i) to[i] = static_cast<std::int8_t>((best[i] & 15) | (best[i + half] & 15) << 4);
  return best_scale;
}

Precision& usual() {
  static Precision precision = Precision::eight_bit;
  return precision;
}

}  // namespace

Precision usual_precision() { return usual(); }
void set_usual_precision(Precision precision) { usual() = precision; }

std::uint64_t weights_size(std::uint64_t rows, std::uint64_t columns, Precision precision) {
  if (precision == Precision::float32) return rows * columns * sizeof(float);
  return rows * blocks_in(columns) * (sizeof(float) + block_length * static_cast<std::uint64_t>(precision) / 8);
}

Weights::Weights(Matrix numbers, Precision precision)
    : rows_(numbers.rows), columns_(numbers.columns), blocks_(blocks_in(columns_)), precision_(precision) {
  if (precision == Precision::float32) {
    numbers_ = std::move(numbers);
    return;
  }
  const std::size_t bytes = block_length * static_cast<std::size_t>(precision) / 8;
  values_.resize(rows_ * blocks_ * bytes);
  scales_.resize(rows_ * blocks_);
  workers().share(rows_, [&](std::size_t first, std::size_t end) {
    for (std::size_t i = first * blocks_; i < end * blocks_; ++i) {
      const Block block = block_of(numbers.row(i / blocks_), i % blocks_);
      std::int8_t* const to = &values_[i * bytes];
      scales_[i] = precision == Precision::eight_bit ? pack_eight_bit(block, to) : pack_four_bit(block, to);
    }
  });
}

void Weights::copy_row(std::size_t row, std::span<float> to) const {
  if (precision_ == Precision::float32) {
    std::ranges::copy(numbers_.row(row), to.begin());
    return;
  }
  for (std::size_t i = 0; i < columns_; ++i) {
    const std::size_t block = row * blocks_ + i / block_length, place = i % block_length;
    int value;
    if (precision_ == Precision::eight_bit) {
      value = values_[block * block_length + place];
    } else {
      constexpr std::size_t half = block_length / 2;
      value = four_bits(values_[block * half + place % half], place >= half);
    }
    to[i] = scales_[block] * static_cast<float>(value);
  }
}

Matrix multiply(const Weights& weights, const Matrix& inputs) {
  if (weights.precision_ == Precision::float32) return multiply(weights.numbers_, inputs);

  // Processors are much faster at multiplying small whole numbers. So the inputs become such numbers too, always
  // with 8 bits.
  const std::size_t blocks = weights.blocks_;
  std::vector<std::int8_t> values(inputs.rows * blocks * block_length);
  std::vector<float> scales(inputs.rows * blocks);
  for (std::size_t i = 0; i < scales.size(); ++i) {
    scales[i] = pack_eight_bit(block_of(inputs.row(i / blocks), i % blocks), &values[i * block_length]);
  }

  const bool eight = weights.precision_ == Precision::eight_bit;
  const auto dots = eight ? instructions().eight_bit_dots : instructions().four_bit_dots;
  const std::size_t row_bytes = blocks * (eight ? block_length : block_length / 2);
  Matrix outputs(inputs.rows, weights.rows_);
  constexpr std::size_t together = 4;  // like for float32
  workers().share((weights.rows_ + together - 1) / together, [&](std::size_t first, std::size_t end) {
    first *= together;
    end = std::min(end * together, weights.rows_);
    dots({&weights.values_[first * row_bytes], &weights.scales_[first * blocks], end - first},
         {values.data(), scales.data(), inputs.rows}, blocks, &outputs.values[first], outputs.columns);
  });
  return outputs;
}

}  // namespace homefire::cpu
