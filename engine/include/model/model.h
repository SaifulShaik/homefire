#pragma once

#include "core/config.h"
#include "cpu/weights.h"
#include "gpu/runner.h"
#include "loader/model_files.h"

#include <memory>
#include <optional>
#include <vector>

namespace homefire {

// The weights of one layer.
struct Layer {
  std::vector<float> attention_norm;
  cpu::Weights query, key, value, attention_out;
  std::vector<float> feed_forward_norm;
  cpu::Weights gate, up, down;
};

// A model that is ready to run.
struct Model {
  explicit Model(const ModelFiles& files, cpu::Precision precision = cpu::Precision::float32);

  ModelConfig config;
  // The last weights, which turn a row of numbers into a score for every token. Smaller models use the
  // embeddings for this a second time.
  const cpu::Weights& output() const { return own_output ? *own_output : embeddings; }

  std::uint64_t size() const;  // how many bytes the weights take up

  cpu::Weights embeddings;  // one row for every token
  std::vector<Layer> layers;
  std::vector<float> final_norm;
  std::optional<cpu::Weights> own_output;
  std::shared_ptr<gpu::Runner> gpu;  // if there is one, the model runs on the graphics chip
};

}  // namespace homefire
