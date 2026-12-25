#include "core/config.h"

#include "core/error.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

namespace homefire::test {
namespace {

using nlohmann::json;

json smollm2_135m() {
  return json::parse(R"({
    "architectures": ["LlamaForCausalLM"], "hidden_act": "silu", "attention_bias": false, "mlp_bias": false,
    "hidden_size": 576, "intermediate_size": 1536, "num_hidden_layers": 30, "num_attention_heads": 9,
    "num_key_value_heads": 3, "vocab_size": 49152, "max_position_embeddings": 8192, "rope_theta": 100000,
    "rope_scaling": null, "rope_interleaved": false, "rms_norm_eps": 1e-05, "tie_word_embeddings": true
  })");
}

// The message the user would see, or "accepted".
std::string answer_to(const std::string& config) {
  try {
    parse_config(config);
  } catch (const Error& problem) {
    return problem.what();
  }
  return "accepted";
}

TEST(Config, ReadsEverySize) {
  const ModelConfig config = parse_config(smollm2_135m().dump());
  EXPECT_EQ(config.hidden_size, 576);
  EXPECT_EQ(config.intermediate_size, 1536);
  EXPECT_EQ(config.num_layers, 30);
  EXPECT_EQ(config.num_heads, 9);
  EXPECT_EQ(config.num_key_value_heads, 3);
  EXPECT_EQ(config.head_size(), 64);
  EXPECT_EQ(config.vocab_size, 49152);
  EXPECT_EQ(config.max_positions, 8192);
  EXPECT_EQ(config.rope_theta, 100000);
  EXPECT_EQ(config.rms_norm_eps, 1e-05);
  EXPECT_TRUE(config.tie_word_embeddings);
}

TEST(Config, RefusesModelsItWouldRunWrongly) {
  const struct {
    const char* setting;
    json value;
    const char* expected;  // part of the message
  } cases[] = {
      {"architectures", json::array({"Qwen2ForCausalLM"}), "its type is Qwen2ForCausalLM"},
      {"architectures", nullptr, "its type is unknown"},
      {"hidden_act", "gelu", "activation function"},
      {"attention_bias", true, "bias"},
      {"mlp_bias", true, "bias"},
      {"rope_scaling", {{"type", "linear"}, {"factor", 2}}, "rope_scaling"},
      {"rope_interleaved", true, "interleaved"},
      {"num_attention_heads", 7, "divided between its heads"},
      {"num_key_value_heads", 2, "share its key/value heads"},
      {"head_dim", 32, "unusual head size"},
      {"hidden_size", 0, "\"hidden_size\""},
      {"hidden_size", -576, "\"hidden_size\""},
      {"hidden_size", 576.5, "\"hidden_size\""},
      {"hidden_size", "576", "\"hidden_size\""},
      {"vocab_size", 18446744073709551615u, "\"vocab_size\""},
      {"rope_theta", nullptr, "\"rope_theta\""},
      {"rms_norm_eps", 0, "\"rms_norm_eps\""},
  };
  for (const auto& [setting, value, expected] : cases) {
    json config = smollm2_135m();
    config[setting] = value;
    const std::string answer = answer_to(config.dump());
    EXPECT_NE(answer.find(expected), std::string::npos) << setting << " = " << value << ": " << answer;
  }
}

TEST(Config, ExplainsWhatIsMissing) {
  const json complete = smollm2_135m();
  for (const auto& [setting, value] : complete.items()) {
    if (!value.is_number()) continue;
    json config = complete;
    config.erase(setting);
    EXPECT_NE(answer_to(config.dump()).find('"' + setting + '"'), std::string::npos) << setting;
  }
  for (const char* broken : {"", "{", "[]", "null", "\xff\xfe"}) {
    EXPECT_EQ(answer_to(broken), "This model's config.json can't be read.") << broken;
  }
  EXPECT_THROW(read_config("/no/such/folder/config.json"), Error);
}

}  // namespace
}  // namespace homefire::test
