#include "loader/model_files.h"

#include "core/error.h"

#include <format>

namespace homefire {

ModelWeights find_weights(const ModelConfig& config, const std::map<std::string, TensorView>& tensors) {
  const auto find = [&](const std::string& name, const std::vector<std::int64_t>& shape) {
    const auto found = tensors.find(name);
    if (found == tensors.end()) throw Error(std::format("The model has no weight called {}.", name));
    if (found->second.shape != shape) {
      throw Error(std::format("The weight {} doesn't have the shape config.json calls for.", name));
    }
    return found->second;
  };
  const auto hidden = config.hidden_size;
  const auto inner = config.intermediate_size;
  const auto key_value = config.num_key_value_heads * config.head_size();

  ModelWeights weights;
  weights.embeddings = find("model.embed_tokens.weight", {config.vocab_size, hidden});
  for (std::int64_t i = 0; i < config.num_layers; ++i) {
    const std::string layer = std::format("model.layers.{}.", i);
    weights.layers.push_back({
        .attention_norm = find(layer + "input_layernorm.weight", {hidden}),
        .query = find(layer + "self_attn.q_proj.weight", {hidden, hidden}),
        .key = find(layer + "self_attn.k_proj.weight", {key_value, hidden}),
        .value = find(layer + "self_attn.v_proj.weight", {key_value, hidden}),
        .attention_out = find(layer + "self_attn.o_proj.weight", {hidden, hidden}),
        .feed_forward_norm = find(layer + "post_attention_layernorm.weight", {hidden}),
        .gate = find(layer + "mlp.gate_proj.weight", {inner, hidden}),
        .up = find(layer + "mlp.up_proj.weight", {inner, hidden}),
        .down = find(layer + "mlp.down_proj.weight", {hidden, inner}),
    });
  }
  weights.final_norm = find("model.norm.weight", {hidden});
  weights.output =
      config.tie_word_embeddings ? weights.embeddings : find("lm_head.weight", {config.vocab_size, hidden});
  return weights;
}

std::uint64_t ModelFiles::memory(cpu::Precision precision) const {
  std::uint64_t size = 0;
  for (const auto& [name, tensor] : file.tensors()) {
    if (tensor.shape.size() != 2) {
      size += sizeof(float) * static_cast<std::uint64_t>(tensor.count());
      continue;
    }
    const bool in_layer = name.starts_with("model.layers.");
    size += cpu::weights_size(static_cast<std::uint64_t>(tensor.shape[0]), static_cast<std::uint64_t>(tensor.shape[1]),
                              in_layer ? precision : cpu::embeddings_precision(precision));
  }
  return size;
}

}  // namespace homefire
