// The math on the graphics chip, compared with exact results or with the processor's.

#include "gpu/gpu.h"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <random>
#include <vector>

namespace homefire::test {
namespace {

using cpu::Precision;

class Gpu : public testing::Test {
 protected:
  void SetUp() override {
    if (!gpu::is_available()) GTEST_SKIP() << "This computer has no graphics chip that the engine can use.";
  }

  cpu::Matrix random_matrix(std::size_t rows, std::size_t columns, float size = 1) {
    std::normal_distribution<float> number(0, size);
    cpu::Matrix result(rows, columns);
    for (float& value : result.values) value = number(random_);
    return result;
  }

  static gpu::Matrix multiply(const cpu::Weights& weights, const cpu::Matrix& inputs) {
    const gpu::Weights copy(weights);
    const gpu::Matrix from(inputs), to(inputs.rows, weights.rows());
    gpu::Work work;
    work.multiply(copy, from, to);
    work.run();
    return to;
  }

  std::mt19937 random_{1};
};

class GpuWeights : public Gpu, public testing::WithParamInterface<Precision> {};

TEST_P(GpuWeights, MultiplyLikeAnExactCalculation) {
  for (const std::size_t columns : {1, 31, 32, 33, 576}) {
    for (const std::size_t rows : {1, 7, 130}) {
      for (const std::size_t tokens : {1, 2, 3, 4, 5, 33}) {
        const cpu::Weights weights(random_matrix(rows, columns, 0.1f), GetParam());
        const cpu::Matrix inputs = random_matrix(tokens, columns);
        const gpu::Matrix outputs = multiply(weights, inputs);
        std::vector<float> row(columns);
        for (std::size_t r = 0; r < rows; ++r) {
          weights.copy_row(r, row);
          for (std::size_t t = 0; t < tokens; ++t) {
            double sum = 0, size = 0;
            for (std::size_t i = 0; i < columns; ++i) {
              const double product = static_cast<double>(row[i]) * inputs.row(t)[i];
              sum += product;
              size += std::abs(product);
            }
            // Each number goes through at most this many roundings: 8 in its block, 4 more until the block is
            // finished, and one for each block. A rounding is off by at most half of a float's last digit.
            const double roundings = 12 + std::ceil(columns / 32.0);
            ASSERT_NEAR(outputs.row(t)[r], sum, roundings * std::numeric_limits<float>::epsilon() / 2 * size + 1e-30)
                << rows << " x " << columns << ", " << tokens << " tokens, output " << r << " of token " << t;
          }
        }
      }
    }
  }
}

TEST_P(GpuWeights, GiveTheSameHoweverManyRowsThereAre) {
  const cpu::Weights weights(random_matrix(200, 576, 0.1f), GetParam());
  const cpu::Matrix inputs = random_matrix(11, 576);
  const gpu::Matrix together = multiply(weights, inputs);
  for (std::size_t t = 0; t < inputs.rows; ++t) {
    cpu::Matrix one(1, 576);
    std::ranges::copy(inputs.row(t), one.values.begin());
    const gpu::Matrix alone = multiply(weights, one);
    ASSERT_TRUE(std::ranges::equal(alone.row(0), together.row(t))) << "token " << t;
  }
}

TEST_P(GpuWeights, KeepABrokenNumberVisible) {
  const cpu::Weights weights(random_matrix(3, 64, 0.1f), GetParam());
  cpu::Matrix inputs = random_matrix(2, 64);
  inputs.row(1)[40] = std::numeric_limits<float>::quiet_NaN();
  const gpu::Matrix outputs = multiply(weights, inputs);
  for (std::size_t r = 0; r < 3; ++r) {
    EXPECT_TRUE(std::isfinite(outputs.row(0)[r]));
    EXPECT_TRUE(std::isnan(outputs.row(1)[r]));
  }
}

INSTANTIATE_TEST_SUITE_P(AllBits, GpuWeights, testing::Values(Precision::float32, Precision::eight_bit, Precision::four_bit),
                         [](const auto& info) { return "With" + std::to_string(static_cast<int>(info.param)) + "Bits"; });

TEST_F(Gpu, NormalizesAddsAndGatesLikeTheProcessor) {
  for (const std::size_t columns : {1, 33, 576}) {
    const cpu::Matrix inputs = random_matrix(5, columns, 3), others = random_matrix(5, columns, 4), weights = random_matrix(1, columns);
    cpu::Matrix expected = cpu::rms_norm(inputs, weights.row(0), 1e-5f);
    for (std::size_t i = 0; i < expected.values.size(); ++i) expected.values[i] += others.values[i];
    cpu::multiply_by_silu(expected.values, others.values);

    const gpu::Matrix from(inputs), other(others), scales(weights), to(5, columns);
    gpu::Work work;
    work.rms_norm(from, scales, 1e-5f, to);
    work.add(to, other);
    work.multiply_by_silu(to, other);
    work.run();
    for (std::size_t r = 0; r < 5; ++r) {
      for (std::size_t i = 0; i < columns; ++i) {
        // An addition can cancel most of a number, so the errors count relative to what went in.
        const float gate = others.row(r)[i], size = (std::abs(gate) + std::abs(weights.row(0)[i]) * 3) * std::abs(gate);
        ASSERT_NEAR(to.row(r)[i], expected.row(r)[i], 2e-6f * size + 1e-9f) << columns << " columns, row " << r << ", number " << i;
      }
    }
  }
}

TEST_F(Gpu, CanLetGoOfWorkThatNeverRan) {
  const gpu::Matrix numbers(random_matrix(2, 32));
  gpu::Work work;
  work.add(numbers, numbers);
}

}  // namespace
}  // namespace homefire::test
