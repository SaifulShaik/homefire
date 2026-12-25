#pragma once

#include "core/config.h"
#include "cpu/math.h"

#include <vector>

namespace homefire {

// Remembers the keys and values of every token so far. Without it, each new token would mean running the
// whole text through the model again.
struct KeyValueCache {
  struct Layer {
    cpu::Matrix keys;  // one row for each token, with its position already applied
    cpu::Matrix values;
  };

  explicit KeyValueCache(const ModelConfig& config) : layers(static_cast<std::size_t>(config.num_layers)) {}

  // How many tokens it holds.
  std::size_t length() const { return layers.front().keys.rows; }

  std::vector<Layer> layers;
};

}  // namespace homefire
