#pragma once

#include "core/config.h"
#include "cpu/math.h"

#include <span>

namespace homefire {

// Rotary positions are how the model knows the order of the tokens. Before queries and keys are compared,
// each is rotated by angles that depend on its position. The result of the comparison then depends on how
// far apart two tokens are.
struct Rotation {
  // Angles for `count` positions in a row, starting with `first_position`.
  Rotation(const ModelConfig& config, std::size_t first_position, std::size_t count);

  // Rotates one head's query or key. `row` counts from the first position given above.
  //
  // Number i is paired with number i + half. The original paper pairs neighbours instead, but these
  // weights were converted for this order, which Hugging Face calls "rotate half".
  void apply(std::size_t row, std::span<float> vector) const;

  cpu::Matrix cosines;  // one row for each position, one column for each pair of numbers
  cpu::Matrix sines;
};

}  // namespace homefire
