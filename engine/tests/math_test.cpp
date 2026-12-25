#include "cpu/math.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numeric>
#include <random>

namespace homefire::test {
namespace {

using cpu::Matrix;

Matrix matrix(std::size_t rows, std::size_t columns, std::vector<float> values) {
  Matrix result(rows, columns);
  result.values = std::move(values);
  return result;
}

TEST(Math, DotWorksForEveryLength) {
  std::mt19937 random(1);
  std::uniform_real_distribution<float> number(-1, 1);
  for (std::size_t length = 0; length <= 100; ++length) {
    std::vector<float> a(length), b(length);
    double expected = 0;
    for (std::size_t i = 0; i < length; ++i) {
      a[i] = number(random);
      b[i] = number(random);
      expected += double{a[i]} * double{b[i]};
    }
    EXPECT_NEAR(cpu::dot(a, b), expected, 1e-6) << length;
  }
}

TEST(Math, MultipliesEveryInputByEveryRowOfWeights) {
  const Matrix weights = matrix(3, 2, {1, 2, 3, 4, 5, 6});
  const Matrix outputs = cpu::multiply(weights, matrix(2, 2, {1, 10, 0, 1}));
  EXPECT_EQ(outputs.rows, 2u);
  EXPECT_EQ(outputs.columns, 3u);
  EXPECT_EQ(outputs.values, (std::vector<float>{21, 43, 65, 2, 4, 6}));
}

TEST(Math, NormalisesEachRowByItself) {
  const std::vector<float> weights = {1, 1, 1, 2};
  const Matrix outputs = cpu::rms_norm(matrix(3, 4, {2, -2, 2, 2, 100, 0, 0, 0, 0, 0, 0, 0}), weights, 1e-5f);
  const std::vector<float> expected = {1, -1, 1, 2, 2, 0, 0, 0, 0, 0, 0, 0};
  for (std::size_t i = 0; i < expected.size(); ++i) EXPECT_NEAR(outputs.values[i], expected[i], 1e-5) << i;
}

TEST(Math, SoftmaxStaysFiniteForHugeScores) {
  std::vector<float> scores = {1000, 1001, -1000};
  cpu::softmax(scores);
  EXPECT_NEAR(scores[0], 1 / (1 + std::exp(1.0)), 1e-6);
  EXPECT_NEAR(scores[1], 1 / (1 + std::exp(-1.0)), 1e-6);
  EXPECT_EQ(scores[2], 0);
}

TEST(Math, SiluIsRightAtTheExtremes) {
  EXPECT_EQ(cpu::silu(0), 0);
  EXPECT_NEAR(cpu::silu(1), 0.7310586, 1e-6);
  EXPECT_NEAR(cpu::silu(-1), -0.2689414, 1e-6);
  EXPECT_EQ(cpu::silu(200), 200);
  EXPECT_EQ(cpu::silu(-200), 0);
}

}  // namespace
}  // namespace homefire::test
