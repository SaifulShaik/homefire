// Checks that the known-correct answers can be read from C++ and agree with each other. Later tests
// compare the engine with these files, so a file that is misread has to be caught here first.

#include "support/reference.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numeric>

namespace homefire::test {
namespace {

using Shape = std::vector<std::int64_t>;

struct ModelFolder {
  std::filesystem::path path;
  bool downloaded;  // true for a real model, which isn't part of the repository
};

// GoogleTest uses this to name each test after its model.
void PrintTo(const ModelFolder& model, std::ostream* out) { *out << model.path.filename().string(); }

class ReferenceAnswers : public ::testing::TestWithParam<ModelFolder> {
 protected:
  void SetUp() override {
    const auto& [folder, downloaded] = GetParam();
    const auto answers = folder / "reference";
    if (downloaded && !std::filesystem::exists(answers)) {
      GTEST_SKIP() << "No answers in " << answers << ". scripts/README.md says how to make them.";
    }
    config_ = read_json(folder / "config.json");
    prompts_ = read_json(answers / "manifest.json")["prompts"];
    for (const auto& [name, prompt] : prompts_.items()) {
      arrays_[name] = read_arrays(answers / (name + ".safetensors"));
    }
    ASSERT_FALSE(arrays_.empty());
  }

  std::int64_t setting(const char* name) const { return config_.at(name).get<std::int64_t>(); }

  nlohmann::json config_;
  nlohmann::json prompts_;
  std::map<std::string, std::map<std::string, Array>> arrays_;  // by prompt, then by step
};

std::vector<float> sum(const Array& a, const Array& b) {
  std::vector<float> result(a.floats.size());
  std::transform(a.floats.begin(), a.floats.end(), b.floats.begin(), result.begin(), std::plus<>());
  return result;
}

TEST_P(ReferenceAnswers, HaveTheShapesTheConfigPromises) {
  const auto hidden = setting("hidden_size"), inner = setting("intermediate_size");
  const auto heads = setting("num_attention_heads"), key_value_heads = setting("num_key_value_heads");
  const auto head = hidden / heads;

  for (const auto& [prompt, arrays] : arrays_) {
    SCOPED_TRACE(prompt);
    const auto ids = prompts_[prompt]["ids"].get<std::vector<std::int64_t>>();
    const auto n = std::ssize(ids);
    std::map<std::string, Shape> expected = {
        {"token_ids", {n}},
        {"embeddings", {n, hidden}},
        {"rope_cos", {n, head}},
        {"rope_sin", {n, head}},
        {"layer0.attention_norm", {n, hidden}},
        {"layer0.query", {n, hidden}},
        {"layer0.key", {n, key_value_heads * head}},
        {"layer0.value", {n, key_value_heads * head}},
        {"layer0.query_rotated", {heads, n, head}},
        {"layer0.key_rotated", {key_value_heads, n, head}},
        {"layer0.attention_weights", {heads, n, n}},
        {"layer0.attention_mixed", {n, hidden}},
        {"layer0.attention_out", {n, hidden}},
        {"layer0.after_attention", {n, hidden}},
        {"layer0.feed_forward_norm", {n, hidden}},
        {"layer0.gate", {n, inner}},
        {"layer0.up", {n, inner}},
        {"layer0.gated", {n, inner}},
        {"layer0.feed_forward_out", {n, hidden}},
        {"final_norm", {n, hidden}},
        {"logits", {n, setting("vocab_size")}},
        {"greedy_tokens", {50}},
        {"greedy_gaps", {50}},
    };
    for (std::int64_t i = 0; i < setting("num_hidden_layers"); ++i) {
      expected["layer" + std::to_string(i) + ".output"] = {n, hidden};
    }

    std::map<std::string, Shape> actual;
    for (const auto& [name, array] : arrays) {
      actual[name] = array.shape;
      const auto count = std::accumulate(array.shape.begin(), array.shape.end(), std::int64_t{1}, std::multiplies<>());
      EXPECT_EQ(std::ssize(array.floats) + std::ssize(array.ints), count) << name;
      EXPECT_TRUE(std::ranges::all_of(array.floats, [](float x) { return std::isfinite(x); })) << name;
    }
    EXPECT_EQ(actual, expected);
    EXPECT_EQ(arrays.at("token_ids").ints, ids);
  }
}

TEST_P(ReferenceAnswers, HoldExactlyWhatPythonWrote) {
  for (const auto& [prompt, arrays] : arrays_) {
    SCOPED_TRACE(prompt);
    for (const auto& [name, array] : arrays) {
      EXPECT_EQ(crc32(array.bytes()), prompts_[prompt]["crc32"][name].get<std::uint32_t>()) << name;
    }
  }
}

// The checksums can't tell whether the script saved the right step under the right name. These can.
TEST_P(ReferenceAnswers, AgreeWithEachOther) {
  for (const auto& [prompt, arrays] : arrays_) {
    SCOPED_TRACE(prompt);
    const auto at = [&](const char* name) -> const Array& { return arrays.at(name); };

    // A layer adds its two results to what came in. Adding two floats gives the same bits on every computer.
    EXPECT_EQ(sum(at("embeddings"), at("layer0.attention_out")), at("layer0.after_attention").floats);
    EXPECT_EQ(sum(at("layer0.after_attention"), at("layer0.feed_forward_out")), at("layer0.output").floats);

    // Attention weights say how a token divides its attention over the tokens so far, so they add up to 1.
    const auto n = at("token_ids").shape[0];
    const auto& weights = at("layer0.attention_weights").floats;
    for (auto row = weights.begin(); row != weights.end(); row += n) {
      ASSERT_NEAR(std::accumulate(row, row + n, 0.0), 1.0, 1e-5);
    }

    // The first token of the answer is the likeliest one after the prompt.
    const auto& logits = at("logits").floats;
    const auto last = logits.end() - setting("vocab_size");
    EXPECT_EQ(std::max_element(last, logits.end()) - last, at("greedy_tokens").ints[0]);
  }
}

// Catches answers made with a different rope_theta from the one the engine will read.
TEST_P(ReferenceAnswers, UseTheConfigsRotaryPositions) {
  const auto head = setting("hidden_size") / setting("num_attention_heads");
  for (const auto& [prompt, arrays] : arrays_) {
    SCOPED_TRACE(prompt);
    const Array& cosines = arrays.at("rope_cos");
    for (std::int64_t position = 0; position < cosines.shape[0]; ++position) {
      for (std::int64_t i = 0; i < head / 2; ++i) {
        const double turn = std::pow(config_["rope_theta"].get<double>(), -2.0 * i / head);
        // The library computes the angle in float32. At position 160 that alone rounds by about 1e-5.
        ASSERT_NEAR(cosines.floats[position * head + i], std::cos(position * turn), 1e-4);
      }
    }
  }
}

INSTANTIATE_TEST_SUITE_P(Tiny, ReferenceAnswers,
                         ::testing::Values(ModelFolder{HOMEFIRE_TEST_DATA "/tiny-grouped-tied", false},
                                           ModelFolder{HOMEFIRE_TEST_DATA "/tiny-full-untied", false}));
INSTANTIATE_TEST_SUITE_P(NeedsDownload, ReferenceAnswers,
                         ::testing::Values(ModelFolder{HOMEFIRE_MODELS "/SmolLM2-135M-Instruct", true}));

}  // namespace
}  // namespace homefire::test
