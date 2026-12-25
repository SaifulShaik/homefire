#pragma once

#include "core/config.h"
#include "cpu/math.h"
#include "loader/model_files.h"

#include <optional>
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
  // The last weights, which turn a row of numbers into a score for every token. Smaller models use the
  // embeddings for this a second time.
  const cpu::Matrix& output() const { return own_output ? *own_output : embeddings; }

  cpu::Matrix embeddings;  // one row for every token
  std::vector<Layer> layers;
  std::vector<float> final_norm;
  std::optional<cpu::Matrix> own_output;
};

}  // namespace homefire
