#pragma once

#include "core/config.h"
#include "core/tensor.h"
#include "cpu/weights.h"
#include "loader/safetensors.h"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace homefire {

struct LayerWeights {
  TensorView attention_norm, query, key, value, attention_out;
  TensorView feed_forward_norm, gate, up, down;
};

struct ModelWeights {
  TensorView embeddings;
  std::vector<LayerWeights> layers;
  TensorView final_norm;
  TensorView output;  // the embeddings again, if the model shares them
};

// Picks out every weight the config calls for. Throws Error if one is missing or has the wrong shape.
ModelWeights find_weights(const ModelConfig& config, const std::map<std::string, TensorView>& tensors);

// A model's folder, opened and checked. The weights point into the file, so keep this for as long as
// they are in use.
struct ModelFiles {
  explicit ModelFiles(const std::filesystem::path& folder)
      : config(read_config(folder / "config.json")),
        file(folder / "model.safetensors"),
        weights(find_weights(config, file.tensors())) {}

  // How many bytes the weights take up once they are loaded.
  std::uint64_t memory(cpu::Precision precision) const;

  ModelConfig config;
  SafetensorsFile file;
  ModelWeights weights;
};

}  // namespace homefire
