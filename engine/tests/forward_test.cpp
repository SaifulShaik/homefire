#include "model/forward.h"
#include "model/rotary.h"

#include "core/error.h"
#include "core/workers.h"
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

// The limit from the project's plan for the final scores.
constexpr float score_tolerance = 1e-3f;

// How far any other step may be off. Behind the first layer some numbers reach 3,000, where float32 itself
// only has steps of 0.0002.
float tolerance_for(const std::string& step, std::span<const float> expected) {
  if (step == "embeddings") return 0;
  if (step.starts_with("layer0.")) return first_layer_tolerance;
  float largest = 0;
  for (const float value : expected) largest = std::max(largest, std::abs(value));
  return std::max(first_layer_tolerance, 1e-5f * largest);
}

std::ptrdiff_t likeliest(std::span<const float> scores) { return std::ranges::max_element(scores) - scores.begin(); }

class ForwardPass : public PromptTest {};

TEST_P(ForwardPass, MatchesPythonAtEveryStep) {
  const Model model{ModelFiles(folder())};
  with_all_instructions([&] {
    KeyValueCache cache(model.config);
    Comparison steps;
    std::ptrdiff_t compared = 0;
    const auto rows = forward(model, tokens<TokenId>("token_ids"), cache, [&](std::string_view name, std::span<const float> found) {
      const std::string step(name);
      // Behind the first layers the library's rounding errors are larger than ours. That is why Python also
      // worked out the exact results there.
      auto expected = answers().find("exact." + step);
      if (expected == answers().end()) expected = answers().find(step);
      if (expected == answers().end()) return;  // Python only saved the inside of the first layer
      const Array& array = expected->second;
      const auto values = step.ends_with("_rotated") ? by_head(found, array.shape) : std::vector(found.begin(), found.end());
      steps.check(step, values, array.floats, tolerance_for(step, array.floats));
      ++compared;
    });
    EXPECT_EQ(steps.first_problem(), "");
    // Everything Python saved, apart from the tokens, the angles and the greedy answers, which aren't steps,
    // the exact results, which are steps it saved twice, and the scores, which come next.
    EXPECT_EQ(compared, std::ranges::count_if(answers(), [](const auto& array) {
      const std::string& step = array.first;
      return !array.second.floats.empty() && !step.starts_with("rope_") && !step.starts_with("greedy_") &&
             !step.starts_with("exact.") && step != "logits";
    })) << "every step that Python saved should be compared";

    Comparison scores;
    std::size_t same_token = 0;
    const std::span<const float> expected = answers().at("logits").floats;
    for (std::size_t i = 0; i < rows.rows; ++i) {
      const auto found = score(model, rows.row(i));
      const auto python = expected.subspan(i * found.size(), found.size());
      scores.check(std::format("the score after token {}", i), found, python, score_tolerance);
      same_token += likeliest(found) == likeliest(python);
    }
    EXPECT_EQ(scores.first_problem(), "");
    EXPECT_EQ(same_token, rows.rows);
    std::cout << std::format("{:<6}final scores: {}. Likeliest token the same at {} of {} positions\n", cpu::instructions().name, scores.summary(),
                             same_token, rows.rows);
  });
}

class ForwardPassOfModel : public ModelTest {};

TEST_P(ForwardPassOfModel, RotatesByTheSameAnglesAsPython) {
  const auto arrays = read_arrays(answers() / "long.safetensors");  // the angles are the same for every prompt
  const Rotation rotation(read_config(folder() / "config.json"), 0, arrays.at("token_ids").ints.size());
  Comparison comparison;
  for (const auto& [name, ours] : {std::pair{"rope_cos", &rotation.cosines}, {"rope_sin", &rotation.sines}}) {
    // The library's rows hold the same angles twice, once for each half.
    std::vector<float> twice;
    for (std::size_t row = 0; row < ours->rows; ++row) {
      for (int half = 0; half < 2; ++half) twice.insert(twice.end(), ours->row(row).begin(), ours->row(row).end());
    }
    comparison.check(name, twice, arrays.at(name).floats, 1e-6f);
  }
  EXPECT_EQ(comparison.first_problem(), "");
}

TEST_P(ForwardPassOfModel, RefusesTokensTheModelDoesNotHave) {
  const Model model{ModelFiles(folder())};
  for (const auto token : {TokenId{-1}, static_cast<TokenId>(model.config.vocab_size)}) {
    EXPECT_THROW(embed(model, std::vector{token}), Error) << token;
  }
}

// Does a check with every version of the innermost loops, and with 32, 8 and 4 bits.
template <typename Check>
void with_all_versions_of(const std::filesystem::path& folder, Check check) {
  for (const auto precision : {cpu::Precision::float32, cpu::Precision::eight_bit, cpu::Precision::four_bit}) {
    SCOPED_TRACE(static_cast<int>(precision));
    const Model model(ModelFiles(folder), precision);
    with_all_instructions([&] { check(model); });
  }
}

class ForwardPassInParts : public ModelTest {};

// Not just close, but the same down to the last bit: it doesn't matter whether a text goes through the
// model at once, in parts, or token by token.
TEST_P(ForwardPassInParts, GivesExactlyTheSameResult) {
  with_all_versions_of(folder(), [&](const Model& model) {
    const auto ids = read_arrays(answers() / "long.safetensors").at("token_ids").ints;
    const std::vector<TokenId> text(ids.begin(), ids.end());
    KeyValueCache whole(model.config);
    const auto expected = forward(model, text, whole);
    for (const std::size_t size : {1, 2, 7, 32}) {
      KeyValueCache cache(model.config);
      cpu::Matrix rows;
      for (std::size_t i = 0; i < text.size(); i += size) {
        rows.append(forward(model, std::span(text).subspan(i, std::min(size, text.size() - i)), cache));
      }
      EXPECT_EQ(rows.values, expected.values) << "in parts of " << size;
      EXPECT_EQ(cache.length(), text.size());
    }
  });
}

class ForwardPassWithThreads : public ModelTest {
 protected:
  void TearDown() override { set_worker_count(usual_worker_count()); }
};

// Also down to the last bit: how many processor cores share the work must never change an answer.
TEST_P(ForwardPassWithThreads, GivesExactlyTheSameResult) {
  with_all_versions_of(folder(), [&](const Model& model) {
    const auto ids = read_arrays(answers() / "long.safetensors").at("token_ids").ints;
    const std::vector<TokenId> text(ids.begin(), ids.end());
    std::vector<float> expected, expected_scores;
    for (const std::size_t threads : {1, 2, 3, 4, 8, 13}) {
      set_worker_count(threads);
      ASSERT_EQ(workers().count(), threads);
      KeyValueCache cache(model.config);
      cpu::Matrix rows = forward(model, std::span(text).first(text.size() - 1), cache);
      rows.append(forward(model, std::span(text).last(1), cache));
      const std::vector<float> scores = score(model, rows.row(rows.rows - 1));
      if (threads == 1) {
        expected = rows.values;
        expected_scores = scores;
      }
      EXPECT_EQ(rows.values, expected) << threads << " threads";
      EXPECT_EQ(scores, expected_scores) << threads << " threads";
    }
  });
}

INSTANTIATE_TEST_SUITE_P(Tiny, ForwardPassWithThreads, tiny_models);
INSTANTIATE_TEST_SUITE_P(NeedsDownload, ForwardPassWithThreads, downloaded_models);
INSTANTIATE_TEST_SUITE_P(Tiny, ForwardPass, tiny_prompts);
INSTANTIATE_TEST_SUITE_P(NeedsDownload, ForwardPass, downloaded_prompts);
INSTANTIATE_TEST_SUITE_P(Tiny, ForwardPassOfModel, tiny_models);
INSTANTIATE_TEST_SUITE_P(NeedsDownload, ForwardPassOfModel, downloaded_models);
INSTANTIATE_TEST_SUITE_P(Tiny, ForwardPassInParts, tiny_models);

}  // namespace
}  // namespace homefire::test
