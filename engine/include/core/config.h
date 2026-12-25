#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>

namespace homefire {

// A model's sizes, read from its config.json. None of them is built into the engine, because models
// with the same architecture still differ in all of these.
struct ModelConfig {
  std::int64_t hidden_size = 0;        // how many numbers describe one token
  std::int64_t intermediate_size = 0;  // the same, inside the feed-forward step
  std::int64_t num_layers = 0;
  std::int64_t num_heads = 0;
  std::int64_t num_key_value_heads = 0;  // fewer than num_heads when several heads share keys and values
  std::int64_t vocab_size = 0;
  std::int64_t max_positions = 0;  // the longest conversation the model was made for, in tokens
  double rope_theta = 0;
  double rms_norm_eps = 0;
  bool tie_word_embeddings = false;  // true when the output layer reuses the embedding weights

  std::int64_t head_size() const { return hidden_size / num_heads; }
};

// Both throw Error if the settings are incomplete, or describe a model this engine can't run.
ModelConfig parse_config(std::string_view json_text);
ModelConfig read_config(const std::filesystem::path& path);

}  // namespace homefire
