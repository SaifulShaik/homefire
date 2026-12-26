// Weights with 8 and 4 bits: packing them, and multiplying with them.

#include "cpu/weights.h"

#include "cpu/instructions.h"
#include "support/models.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <limits>
#include <random>
#include <vector>

namespace homefire::test {
namespace {

using cpu::block_length;
using cpu::Matrix;
using cpu::Precision;
using cpu::Weights;

std::mt19937& random_source() {
  static std::mt19937 source(1);
  return source;
}

// Numbers like in a real model: most of them small, a few large.
Matrix random_matrix(std::size_t rows, std::size_t columns) {
  std::normal_distribution<float> number(0, 0.1f);
  Matrix result(rows, columns);
  for (float& value : result.values) value = number(random_source());
  return result;
}

float largest_in_block(const Matrix& matrix, std::size_t row, std::size_t column) {
  float largest = 0;
  const std::size_t first = column / block_length * block_length;
  for (std::size_t i = first; i < std::min(first + block_length, matrix.columns); ++i) {
    largest = std::max(largest, std::abs(matrix.row(row)[i]));
  }
  return largest;
}

TEST(Weights, WithEightBitsAreOffByHalfAStepAtMost) {
  for (const std::size_t columns : {1, 31, 32, 33, 100, 576}) {
    const Matrix numbers = random_matrix(5, columns);
    const Weights weights(numbers, Precision::eight_bit);
    std::vector<float> row(columns);
    for (std::size_t r = 0; r < 5; ++r) {
      weights.copy_row(r, row);
      for (std::size_t i = 0; i < columns; ++i) {
        const float step = largest_in_block(numbers, r, i) / 127;
        ASSERT_LE(std::abs(row[i] - numbers.row(r)[i]), 0.501f * step) << columns << " columns, number " << i;
      }
    }
  }
}

// The simplest way to get to 4 bits: the largest number becomes -8, and all others are rounded to the nearest step.
double simple_four_bit_error(std::span<const float> numbers) {
  float extreme = 0;
  for (const float number : numbers) {
    if (std::abs(number) > std::abs(extreme)) extreme = number;
  }
  const float scale = extreme / -8;
  double error = 0;
  for (const float number : numbers) {
    const float back = std::clamp(std::round(number / scale), -8.0f, 7.0f) * scale;
    error += std::pow(back - number, 2);
  }
  return error;
}

TEST(Weights, WithFourBitsAreCloserThanWithTheSimplestScale) {
  const Matrix numbers = random_matrix(200, block_length);
  const Weights weights(numbers, Precision::four_bit);
  double total = 0, simple_total = 0;
  for (std::size_t r = 0; r < numbers.rows; ++r) {
    std::vector<float> row(block_length);
    weights.copy_row(r, row);
    double error = 0;
    for (std::size_t i = 0; i < row.size(); ++i) error += std::pow(row[i] - numbers.row(r)[i], 2);
    const double simple = simple_four_bit_error(numbers.row(r));
    EXPECT_LE(error, simple * 1.0001) << "block " << r;
    total += error;
    simple_total += simple;
  }
  EXPECT_LT(total, 0.9 * simple_total);
}

TEST(Weights, KeepNumbersThatFitExactly) {
  Matrix numbers(1, 40);
  for (std::size_t i = 0; i < 40; ++i) numbers.values[i] = 0.5f * static_cast<float>(static_cast<int>(i % 16) - 8);
  std::vector<float> row(40);
  Weights(numbers, Precision::four_bit).copy_row(0, row);
  for (std::size_t i = 0; i < 40; ++i) EXPECT_NEAR(row[i], numbers.values[i], 1e-6) << i;
  Weights(Matrix(1, 40), Precision::four_bit).copy_row(0, row);
  EXPECT_EQ(row, std::vector<float>(40)) << "zeros stay zeros";
}

TEST(Weights, TakeUpLessMemoryWithFewerBits) {
  EXPECT_EQ(cpu::weights_size(10, 64, Precision::float32), 10 * 64 * 4);
  EXPECT_EQ(cpu::weights_size(10, 64, Precision::eight_bit), 10 * 2 * (32 + 4));
  EXPECT_EQ(cpu::weights_size(10, 64, Precision::four_bit), 10 * 2 * (16 + 4));
  EXPECT_EQ(cpu::weights_size(10, 65, Precision::four_bit), 10 * 3 * (16 + 4)) << "blocks are never cut";
}

// Compares every version with the same sum in whole numbers and doubles, for all ways to cut the work.
TEST(PackedDots, AreRightForEveryVersion) {
  std::uniform_int_distribution<int> eight(-127, 127), pair(-128, 127);
  std::uniform_real_distribution<float> scale(0.001f, 0.1f);
  constexpr float untouched = 12345;
  with_all_instructions([&] {
    for (const bool four_bit : {false, true}) {
      const std::size_t bytes = four_bit ? block_length / 2 : block_length;
      for (const std::size_t blocks : {1, 2, 3, 18}) {
        for (std::size_t weight_rows = 1; weight_rows <= 9; ++weight_rows) {
          for (std::size_t input_rows = 1; input_rows <= 5; ++input_rows) {
            std::vector<std::int8_t> weights(weight_rows * blocks * bytes), inputs(input_rows * blocks * block_length);
            std::vector<float> weight_scales(weight_rows * blocks), input_scales(input_rows * blocks);
            for (auto& value : weights) value = static_cast<std::int8_t>(four_bit ? pair(random_source()) : eight(random_source()));
            for (auto& value : inputs) value = static_cast<std::int8_t>(eight(random_source()));
            // The largest sums there can be.
            std::fill_n(weights.begin(), bytes, static_cast<std::int8_t>(four_bit ? -120 : -127));  // -120 is -8 twice
            std::fill_n(inputs.begin(), block_length, std::int8_t{-127});
            for (float& value : weight_scales) value = scale(random_source());
            for (float& value : input_scales) value = scale(random_source());
            const std::size_t stride = weight_rows + 2;
            std::vector<float> results(input_rows * stride, untouched);
            const auto dots = four_bit ? cpu::instructions().four_bit_dots : cpu::instructions().eight_bit_dots;
            dots({weights.data(), weight_scales.data(), weight_rows}, {inputs.data(), input_scales.data(), input_rows},
                 blocks, results.data(), stride);
            for (std::size_t i = 0; i < input_rows; ++i) {
              for (std::size_t w = 0; w < stride; ++w) {
                if (w >= weight_rows) {
                  ASSERT_EQ(results[i * stride + w], untouched) << "wrote outside of the results";
                  continue;
                }
                double expected = 0, size = 0;
                for (std::size_t block = 0; block < blocks; ++block) {
                  int whole = 0, whole_size = 0;
                  for (std::size_t k = 0; k < block_length; ++k) {
                    const std::int8_t stored = weights[(w * blocks + block) * bytes + k % bytes];
                    const int weight = four_bit ? cpu::four_bits(stored, k >= bytes) : stored;
                    const int product = weight * inputs[(i * blocks + block) * block_length + k];
                    whole += product;
                    whole_size += std::abs(product);
                  }
                  const double scales = double{weight_scales[w * blocks + block]} * double{input_scales[i * blocks + block]};
                  expected += whole * scales;
                  size += whole_size * scales;
                }
                // Each block adds one rounded sum, and 8 parts and two scales are rounded on top of that.
                const double allowed = static_cast<double>(blocks + 5) * std::numeric_limits<float>::epsilon() * size;
                ASSERT_NEAR(results[i * stride + w], expected, allowed)
                    << (four_bit ? 4 : 8) << " bits, " << blocks << " blocks, " << weight_rows << " x " << input_rows;
              }
            }
          }
        }
      }
    }
  });
}

// The whole way, from ordinary numbers to ordinary numbers. The columns don't fill the last block.
TEST(Weights, GiveNearlyTheSameResultsWithFewerBits) {
  const Matrix numbers = random_matrix(37, 300), inputs = random_matrix(3, 300);
  const Matrix exact = multiply(numbers, inputs);
  with_all_instructions([&] {
    for (const auto& [precision, allowed] : {std::pair{Precision::eight_bit, 0.01}, {Precision::four_bit, 0.12}}) {
      const Matrix found = multiply(Weights(numbers, precision), inputs);
      ASSERT_EQ(found.rows, 3u);
      ASSERT_EQ(found.columns, 37u);
      double error = 0, size = 0;
      for (std::size_t i = 0; i < exact.values.size(); ++i) {
        error += std::pow(found.values[i] - exact.values[i], 2);
        size += std::pow(exact.values[i], 2);
      }
      EXPECT_LT(std::sqrt(error / size), allowed) << static_cast<int>(precision) << " bits";
    }
  });
}

TEST(Weights, KeepBrokenNumbersVisible) {
  const Matrix numbers = random_matrix(5, 64);
  for (const float broken : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
    Matrix inputs = random_matrix(2, 64);
    inputs.values[40] = broken;
    with_all_instructions([&] {
      for (const Precision precision : {Precision::eight_bit, Precision::four_bit}) {
        const Matrix found = multiply(Weights(numbers, precision), inputs);
        for (std::size_t i = 0; i < 5; ++i) {
          EXPECT_TRUE(std::isnan(found.row(0)[i]));
          EXPECT_TRUE(std::isfinite(found.row(1)[i])) << "the other input is fine";
        }
      }
    });
  }
}

}  // namespace
}  // namespace homefire::test
