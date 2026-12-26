// Every version of the innermost loops has to give the right results, whichever one the processor gets.

#include "cpu/instructions.h"

#include "core/error.h"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <random>
#include <string>

namespace homefire::test {
namespace {

using cpu::Instructions;
using cpu::Rows;

// Every addition or multiplication may be wrong by half of this, measured against its result. So a sum of n numbers
// can be off by n times that in the worst case. The limits below come from there.
constexpr double epsilon = std::numeric_limits<float>::epsilon();

constexpr float untouched = 12345;
constexpr float not_a_number = std::numeric_limits<float>::quiet_NaN();

std::vector<float> random_numbers(std::size_t count, float limit = 1) {
  static std::mt19937 random(1);
  std::uniform_real_distribution<float> number(-limit, limit);
  std::vector<float> result(count);
  for (float& value : result) value = number(random);
  return result;
}

// Rows with a gap after each one, except after the last. So whoever reads too far leaves the memory that belongs
// to the rows, which the memory checks notice.
struct Table {
  Table(std::size_t rows, std::size_t length, std::size_t gap)
      : stride(length + gap), values(random_numbers(rows * stride - gap)), all{values.data(), rows, stride} {}
  Table(const Table&) = delete;
  std::size_t stride;
  std::vector<float> values;
  Rows all;
  Rows some(std::size_t first, std::size_t count) const { return {values.data() + first * stride, count, stride}; }
  const float* row(std::size_t i) const { return values.data() + i * stride; }
};

class EveryInstructions : public testing::TestWithParam<const Instructions*> {};

TEST_P(EveryInstructions, WorksOutAllDotProducts) {
  for (const std::size_t length : {1, 2, 7, 8, 9, 15, 16, 17, 31, 40, 64, 100, 576}) {
    for (std::size_t weight_rows = 1; weight_rows <= 9; ++weight_rows) {
      for (std::size_t input_rows = 1; input_rows <= 5; ++input_rows) {
        const Table weights(weight_rows, length, 3), inputs(input_rows, length, 5);
        const std::size_t stride = weight_rows + 2;
        std::vector<float> results(input_rows * stride, untouched);
        GetParam()->dots(weights.all, inputs.all, length, results.data(), stride);
        for (std::size_t i = 0; i < input_rows; ++i) {
          for (std::size_t w = 0; w < stride; ++w) {
            const float found = results[i * stride + w];
            if (w >= weight_rows) {
              ASSERT_EQ(found, untouched) << "wrote outside of the results";
              continue;
            }
            double expected = 0, size = 0;
            for (std::size_t k = 0; k < length; ++k) {
              const double product = double{weights.row(w)[k]} * double{inputs.row(i)[k]};
              expected += product;
              size += std::abs(product);
            }
            // At least eight sums side by side, which are added up in the end.
            const double additions = static_cast<double>(length) / 8 + 8;
            ASSERT_NEAR(found, expected, size * additions * epsilon / 2) << length << " numbers, weights " << w << ", input " << i;
            // The same alone as together with others, down to the last bit.
            float alone = 0;
            GetParam()->dots(weights.some(w, 1), inputs.some(i, 1), length, &alone, 1);
            ASSERT_EQ(found, alone) << length << " numbers, weights " << w << ", input " << i;
          }
        }
      }
    }
  }
}

TEST_P(EveryInstructions, MixesValues) {
  for (const std::size_t length : {1, 7, 8, 9, 33, 64, 75, 136}) {
    for (const std::size_t value_rows : {1, 2, 63, 64, 65, 200}) {
      const std::size_t result_rows = 3;
      const Table shares(result_rows, value_rows, 1), values(value_rows, length, 4);
      const std::size_t stride = length + 2;
      const std::vector<float> before = random_numbers(result_rows * stride);
      std::vector<float> results = before;
      GetParam()->mix(shares.all, values.all, length, results.data(), stride);
      for (std::size_t r = 0; r < result_rows; ++r) {
        std::vector<float> alone(before.begin() + r * stride, before.begin() + (r + 1) * stride);
        GetParam()->mix(shares.some(r, 1), values.all, length, alone.data(), stride);
        for (std::size_t i = 0; i < stride; ++i) {
          const float found = results[r * stride + i];
          double expected = before[r * stride + i], size = std::abs(expected);
          for (std::size_t v = 0; v < value_rows && i < length; ++v) {
            const double product = double{shares.row(r)[v]} * double{values.row(v)[i]};
            expected += product;
            size += std::abs(product);
          }
          const double additions = i < length ? static_cast<double>(value_rows) + 1 : 0;
          ASSERT_NEAR(found, expected, size * additions * epsilon / 2) << value_rows << " values of " << length << " numbers, at " << i;
          ASSERT_EQ(found, alone[i]) << value_rows << " values of " << length << " numbers, at " << i;
        }
      }
    }
  }
}

TEST_P(EveryInstructions, TurnsScoresIntoShares) {
  for (std::size_t count = 1; count <= 70; ++count) {
    const std::vector<float> scores = random_numbers(count, 20);
    double largest = scores[0], sum = 0;
    for (const float score : scores) largest = std::max(largest, double{score});
    for (const float score : scores) sum += std::exp(score - largest);
    std::vector<float> shares = scores;
    GetParam()->softmax(shares.data(), count);
    for (std::size_t i = 0; i < count; ++i) {
      const double below = largest - scores[i];
      const double expected = std::exp(-below) / sum;
      // An error in x turns up in e^x multiplied by x. The 8 is for e^x itself, the sum and the division.
      ASSERT_NEAR(shares[i], expected, expected * (below / 2 + 8) * epsilon) << i << " of " << count;
    }
  }
}

TEST_P(EveryInstructions, KeepsSharesFiniteForHugeScores) {
  for (const float far : {1000, -1000}) {
    std::vector<float> scores = {far, far + 1, far - 2000};
    GetParam()->softmax(scores.data(), scores.size());
    EXPECT_NEAR(scores[0], 1 / (1 + std::exp(1.0)), 1e-6) << far;
    EXPECT_NEAR(scores[1], 1 / (1 + std::exp(-1.0)), 1e-6) << far;
    EXPECT_EQ(scores[2], 0) << far;
  }
}

// Next to a score of 0, the share of a score far below it is e^x and nothing else.
TEST_P(EveryInstructions, WorksOutPowersAsExactlyAsAFloatCan) {
  for (float x = -80; x < -20; x += 0.01f) {
    std::vector<float> scores = {0, x};
    GetParam()->softmax(scores.data(), scores.size());
    ASSERT_NEAR(scores[1], std::exp(double{x}), std::exp(double{x}) * 0.7 * epsilon) << x;
  }
}

TEST_P(EveryInstructions, WorksOutTheActivation) {
  std::vector<float> gates;
  for (float gate = -30; gate <= 30; gate += 0.01f) gates.push_back(gate);
  std::vector<float> found(gates.size(), 2);
  GetParam()->multiply_by_silu(found.data(), gates.data(), gates.size());
  for (std::size_t i = 0; i < gates.size(); ++i) {
    const double expected = 2 * gates[i] / (1 + std::exp(-double{gates[i]}));
    // Half a step each for the addition, the division and the multiplication, and up to 0.7 for e^x.
    ASSERT_NEAR(found[i], expected, std::abs(expected) * 2.2 * epsilon) << gates[i];
  }
}

TEST_P(EveryInstructions, WorksOutTheActivationAtTheExtremes) {
  for (const auto [gate, expected] : {std::pair{0.0f, 0.0f}, {87.0f, 87.0f}, {200.0f, 200.0f}, {1e30f, 1e30f},
                                      {-89.0f, 0.0f}, {-200.0f, 0.0f}, {-1e30f, 0.0f}}) {
    float number = 1;
    GetParam()->multiply_by_silu(&number, &gate, 1);
    EXPECT_NEAR(number, expected, 1e-30) << gate;
  }
}

// How the work is cut into pieces decides where in a vector a number ends up.
TEST_P(EveryInstructions, DoesNotCareWhereANumberStands) {
  const std::vector<float> gates = random_numbers(40, 10), numbers = random_numbers(40);
  std::vector<float> together = numbers;
  GetParam()->multiply_by_silu(together.data(), gates.data(), gates.size());
  for (std::size_t i = 0; i < gates.size(); ++i) {
    float alone = numbers[i];
    GetParam()->multiply_by_silu(&alone, &gates[i], 1);
    EXPECT_EQ(alone, together[i]) << i;
  }
}

// A damaged model leads to numbers that aren't numbers. They must stay visible instead of turning into an answer
// that looks fine.
TEST_P(EveryInstructions, DoesNotHideBrokenNumbers) {
  for (const std::size_t place : {0, 3, 9}) {
    std::vector<float> broken(10, 1), numbers(10, 1), ones(10, 1);
    broken[place] = not_a_number;
    float dot = 0;
    GetParam()->dots({broken.data(), 1, 10}, {ones.data(), 1, 10}, 10, &dot, 1);
    EXPECT_TRUE(std::isnan(dot)) << place;
    GetParam()->multiply_by_silu(numbers.data(), broken.data(), 10);
    for (std::size_t i = 0; i < 10; ++i) EXPECT_EQ(std::isnan(numbers[i]), i == place) << place << ' ' << i;
    GetParam()->softmax(broken.data(), 10);
    EXPECT_TRUE(std::isnan(broken[place])) << place;
  }
}

INSTANTIATE_TEST_SUITE_P(Cpu, EveryInstructions, testing::ValuesIn(cpu::available_instructions()),
                         [](const auto& info) { return std::string(info.param->name); });

TEST(ChoosingInstructions, TakesTheFastestByItself) {
  const auto available = cpu::available_instructions();
  EXPECT_EQ(&cpu::instructions(), available.front());
  EXPECT_EQ(available.back()->name, "plain") << "every processor can run this one";
#if defined(__aarch64__)
  EXPECT_EQ(available.front()->name, "neon");
#endif
}

TEST(ChoosingInstructions, CanBeOverruled) {
  cpu::set_instructions("plain");
  EXPECT_EQ(cpu::instructions().name, "plain");
  try {
    cpu::set_instructions("mmx");
    FAIL() << "no version has this name";
  } catch (const Error& error) {
    EXPECT_NE(std::string(error.what()).find("plain"), std::string::npos) << error.what();
  }
  EXPECT_EQ(cpu::instructions().name, "plain") << "a wrong name changes nothing";
  cpu::set_instructions(cpu::available_instructions().front()->name);
}

}  // namespace
}  // namespace homefire::test
