#pragma once

#include "core/config.h"
#include "cpu/math.h"
#include "loader/model_files.h"

#include <vector>

namespace homefire {

// The weights of one layer, as float32.
struct Layer {
  std::vector<float> attention_norm;
  cpu::Matrix query, key, value, attention_out;
  std::vector<float> feed_forward_norm;
  cpu::Matrix gate, up, down;
};

// A model that is ready to run on the CPU.
struct Model {
  explicit Model(const ModelFiles& files);

  ModelConfig config;
  cpu::Matrix embeddings;  // one row for every token
  std::vector<Layer> layers;
};

}  // namespace homefire
