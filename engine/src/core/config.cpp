#include "core/config.h"

#include "core/error.h"

#include <format>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <string>

namespace homefire {
namespace {

using nlohmann::json;

std::int64_t read_size(const json& config, const char* name) {
  const auto found = config.find(name);
  if (found != config.end() && found->is_number_integer()) {
    const auto value = found->get<std::int64_t>();
    // The upper limit is far beyond any real model. It keeps later multiplications from overflowing.
    if (value >= 1 && value <= 100'000'000) return value;
  }
  throw Error(std::format("This model's config.json has no usable \"{}\".", name));
}

double read_positive_number(const json& config, const char* name) {
  const auto found = config.find(name);
  if (found != config.end() && found->is_number() && found->get<double>() > 0) return found->get<double>();
  throw Error(std::format("This model's config.json has no usable \"{}\".", name));
}

// For settings that change the math in ways the engine doesn't implement. Ignoring one would produce
// nonsense with no hint of why.
void refuse_if(bool unsupported, const std::string& reason) {
  if (unsupported) throw Error("Homefire can't run this model: " + reason + ".");
}

bool is_set(const json& config, const char* name) {
  const auto found = config.find(name);
  return found != config.end() && !found->is_null() && *found != false;
}

}  // namespace

ModelConfig parse_config(std::string_view json_text) {
  const json config = json::parse(json_text, nullptr, /*allow_exceptions=*/false);
  if (!config.is_object()) throw Error("This model's config.json can't be read.");

  const auto architectures = config.value("architectures", json::array());
  const std::string architecture =
      architectures.is_array() && !architectures.empty() && architectures[0].is_string() ? architectures[0] : "unknown";
  refuse_if(architecture != "LlamaForCausalLM",
            std::format("its type is {}, and only LlamaForCausalLM is supported", architecture));
  refuse_if(config.value("hidden_act", json("silu")) != "silu", "it uses an activation function other than SiLU");
  refuse_if(is_set(config, "attention_bias") || is_set(config, "mlp_bias"), "its layers have bias weights");
  refuse_if(is_set(config, "rope_scaling"), "it uses rope_scaling");
  refuse_if(is_set(config, "rope_interleaved"), "it stores its rotary positions interleaved");

  ModelConfig result;
  result.hidden_size = read_size(config, "hidden_size");
  result.intermediate_size = read_size(config, "intermediate_size");
  result.num_layers = read_size(config, "num_hidden_layers");
  result.num_heads = read_size(config, "num_attention_heads");
  result.num_key_value_heads = read_size(config, "num_key_value_heads");
  result.vocab_size = read_size(config, "vocab_size");
  result.max_positions = read_size(config, "max_position_embeddings");
  result.rope_theta = read_positive_number(config, "rope_theta");
  result.rms_norm_eps = read_positive_number(config, "rms_norm_eps");
  result.tie_word_embeddings = is_set(config, "tie_word_embeddings");

  refuse_if(result.hidden_size % result.num_heads != 0, "its hidden size can't be divided between its heads");
  refuse_if(result.num_heads % result.num_key_value_heads != 0, "its heads can't share its key/value heads evenly");
  refuse_if(result.head_size() % 2 != 0, "its heads have an odd size, which rotary positions can't use");
  refuse_if(is_set(config, "head_dim") && config["head_dim"] != result.head_size(), "it uses an unusual head size");
  return result;
}

ModelConfig read_config(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) throw Error(std::format("Can't open {}.", path.string()));
  return parse_config(std::string(std::istreambuf_iterator<char>(file), {}));
}

}  // namespace homefire
