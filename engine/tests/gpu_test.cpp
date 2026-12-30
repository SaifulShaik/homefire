// The math on the graphics chip, compared with exact results or with the processor's.

#include "gpu/gpu.h"

#include "model/forward.h"
#include "model/loaded_model.h"
#include "support/models.h"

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
  for (const std::size_t columns : {1, 31, 32, 33, 576, 1536}) {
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
            // A rounding is off by at most half of a float's last digit. In a long row a number goes through more
            // roundings than this, up to 32 for each block of its piece. But they go up and down and mostly cancel
            // out, so the limit is stricter than the worst case.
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

class ModelOnGpu : public PromptTest {
 protected:
  void SetUp() override {
    if (!gpu::is_available()) GTEST_SKIP() << "This computer has no graphics chip that the engine can use.";
    PromptTest::SetUp();
  }
};

std::ptrdiff_t likeliest(std::span<const float> scores) { return std::ranges::max_element(scores) - scores.begin(); }

// The same limits as for the processor, because the chip calculates with float32 too.
TEST_P(ModelOnGpu, GivesPythonsScores) {
  const LoadedModel loaded(folder(), Precision::float32, gpu::Choice::graphics);
  KeyValueCache cache(loaded.model.config);
  const cpu::Matrix scores = score(loaded.model, forward(loaded.model, tokens<TokenId>("token_ids"), cache));
  const std::span<const float> expected = answers().at("logits").floats;
  ASSERT_EQ(scores.values.size(), expected.size());
  float largest = 0;
  for (std::size_t i = 0; i < expected.size(); ++i) largest = std::max(largest, std::abs(scores.values[i] - expected[i]));
  EXPECT_LE(largest, 1e-3f);
  for (std::size_t i = 0; i < scores.rows; ++i) {
    EXPECT_EQ(likeliest(scores.row(i)), likeliest(expected.subspan(i * scores.columns, scores.columns))) << "after token " << i;
  }
  std::cout << "largest difference " << largest << '\n';
}

TEST_P(ModelOnGpu, GivesExactlyTheSameInPartsAndTogether) {
  for (const Precision precision : {Precision::float32, Precision::eight_bit, Precision::four_bit}) {
    const LoadedModel loaded(folder(), precision, gpu::Choice::graphics);
    const Model& model = loaded.model;
    const auto text = tokens<TokenId>("token_ids");
    KeyValueCache whole(model.config), parts(model.config);
    const cpu::Matrix expected = forward(model, text, whole);
    // Read in parts of different sizes, each time next to another text.
    for (std::size_t start = 0, size = 1; start < text.size(); start += size, size = size % 7 + 1) {
      const auto part = std::span(text).subspan(start, std::min(size, text.size() - start));
      KeyValueCache other(model.config);
      const std::vector<TextPart> both = {{std::span(text).first(1 + start % 3 % text.size()), &other}, {part, &parts}};
      const std::size_t before = both[0].tokens.size();
      const cpu::Matrix found = forward(model, both);
      for (std::size_t i = 0; i < part.size(); ++i) {
        ASSERT_TRUE(std::ranges::equal(found.row(before + i), expected.row(start + i))) << static_cast<int>(precision) << " bits, token " << start + i;
      }
    }
  }
}

TEST(AutomaticChoice, LeavesSmallModelsToTheProcessor) {
  const std::filesystem::path tiny = std::filesystem::path(HOMEFIRE_TEST_DATA) / "tiny-grouped-tied";
  EXPECT_FALSE(LoadedModel(tiny, Precision::eight_bit, gpu::Choice::automatic).model.gpu);
}

INSTANTIATE_TEST_SUITE_P(Tiny, ModelOnGpu, tiny_prompts);
INSTANTIATE_TEST_SUITE_P(NeedsDownload, ModelOnGpu, downloaded_prompts);

}  // namespace
}  // namespace homefire::test
