#include "model/forward.h"

#include "core/error.h"
#include "support/models.h"
#include "support/reference.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <iostream>

namespace homefire::test {
namespace {

// Phase 1 worked out the first layer a second time by hand, in numpy, and got within 0.000056 of the
// library. So a correct engine can come this close, and a mistake in the math is far larger than this.
constexpr float first_layer_tolerance = 1e-4f;

// Compares step after step and remembers the first one that is wrong, which is where the mistake is.
class Comparison {
 public:
  void check(const std::string& step, std::span<const float> found, std::span<const float> expected, float tolerance) {
    if (!first_problem_.empty()) return;
    if (found.size() != expected.size()) {
      first_problem_ = std::format("{} has {} numbers instead of {}", step, found.size(), expected.size());
      return;
    }
    for (std::size_t i = 0; i < found.size(); ++i) {
      const float difference = std::abs(found[i] - expected[i]);
      if (!(difference <= tolerance)) {  // also true if one of them isn't a number
        first_problem_ = std::format("{} is the first step that differs: number {} is {} instead of {}", step, i,
                                     found[i], expected[i]);
        return;
      }
      if (difference > largest_) {
        largest_ = difference;
        largest_in_ = step;
      }
    }
  }

  const std::string& first_problem() const { return first_problem_; }
  std::string summary() const { return std::format("largest difference {:.1e}, in {}", largest_, largest_in_); }

 private:
  std::string first_problem_;
  float largest_ = 0;
  std::string largest_in_;
};

// Reorders [token][head][number], which the engine uses, to [head][token][number], which the library uses.
std::vector<float> by_head(std::span<const float> values, const std::vector<std::int64_t>& shape) {
  const auto heads = static_cast<std::size_t>(shape[0]);
  const auto tokens = static_cast<std::size_t>(shape[1]);
  const auto size = static_cast<std::size_t>(shape[2]);
  std::vector<float> result;
  for (std::size_t head = 0; head < heads; ++head) {
    for (std::size_t token = 0; token < tokens; ++token) {
      const auto part = values.subspan((token * heads + head) * size, size);
      result.insert(result.end(), part.begin(), part.end());
    }
  }
  return result;
}

class ForwardPass : public ModelTest {
 protected:
  void SetUp() override {
    ModelTest::SetUp();
    if (IsSkipped()) return;
    model_ = std::make_unique<Model>(ModelFiles(folder()));
    const auto manifest = read_json(answers() / "manifest.json");
    for (const auto& [name, prompt] : manifest["prompts"].items()) {
      prompts_[name] = read_arrays(answers() / (name + ".safetensors"));
    }
    ASSERT_FALSE(prompts_.empty());
  }

  static std::vector<TokenId> tokens_of(const std::map<std::string, Array>& arrays) {
    const auto& ids = arrays.at("token_ids").ints;
    return {ids.begin(), ids.end()};
  }

  std::unique_ptr<Model> model_;
  std::map<std::string, std::map<std::string, Array>> prompts_;
};

TEST_P(ForwardPass, FirstLayerMatchesPythonAtEveryStep) {
  Comparison comparison;
  std::ptrdiff_t steps = 0;
  std::ptrdiff_t saved_steps = 0;
  for (const auto& [prompt, arrays] : prompts_) {
    const auto tokens = tokens_of(arrays);
    const auto hidden = embed(*model_, tokens);
    comparison.check(prompt + ": embeddings", hidden.values, arrays.at("embeddings").floats, 0);

    const Rotation rotation(model_->config, 0, tokens.size());
    for (const auto& [name, ours] : {std::pair{"rope_cos", &rotation.cosines}, {"rope_sin", &rotation.sines}}) {
      // The library's rows hold the same angles twice, once for each half.
      std::vector<float> twice;
      for (std::size_t row = 0; row < ours->rows; ++row) {
        for (int half = 0; half < 2; ++half) twice.insert(twice.end(), ours->row(row).begin(), ours->row(row).end());
      }
      comparison.check(prompt + ": " + name, twice, arrays.at(name).floats, 1e-6f);
    }

    run_layer(model_->config, model_->layers[0], rotation, hidden, [&](std::string_view step, std::span<const float> found) {
      const std::string name = std::format("layer0.{}", step);
      const Array& expected = arrays.at(name);
      const bool rotated = step.ends_with("_rotated");
      const auto values = rotated ? by_head(found, expected.shape) : std::vector(found.begin(), found.end());
      comparison.check(prompt + ": " + name, values, expected.floats, first_layer_tolerance);
      ++steps;
    });
    saved_steps += std::ranges::count_if(arrays, [](const auto& array) { return array.first.starts_with("layer0."); });
  }
  EXPECT_EQ(comparison.first_problem(), "");
  EXPECT_EQ(steps, saved_steps) << "every step that Python saved should be compared";
  std::cout << GetParam().folder.filename().string() << ": " << comparison.summary() << '\n';
}

TEST_P(ForwardPass, RefusesTokensTheModelDoesNotHave) {
  for (const auto token : {TokenId{-1}, static_cast<TokenId>(model_->config.vocab_size)}) {
    EXPECT_THROW(embed(*model_, std::vector{token}), Error) << token;
  }
}

INSTANTIATE_TEST_SUITE_P(Tiny, ForwardPass, tiny_models);
INSTANTIATE_TEST_SUITE_P(NeedsDownload, ForwardPass, downloaded_models);

}  // namespace
}  // namespace homefire::test
