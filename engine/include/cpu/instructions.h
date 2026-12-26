#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace homefire::cpu {

// Some rows of a table. `stride` is how many numbers lie between the starts of two rows.
struct Rows {
  const float* first = nullptr;
  std::size_t count = 0;
  std::size_t stride = 0;
};

// How many numbers share one scale in weights with 8 or 4 bits.
inline constexpr std::size_t block_length = 32;

// Rows of small whole numbers, one right after the other. cpu/weights.h explains them. Numbers with 4 bits
// are stored in pairs: the first half of a block in the lower bits, the second half in the upper ones.
struct PackedRows {
  const std::int8_t* values = nullptr;
  const float* scales = nullptr;  // one for each block
  std::size_t count = 0;
};

// One of the two whole numbers from -8 to 7 that share a byte.
constexpr int four_bits(std::int8_t pair, bool upper) { return (((upper ? pair >> 4 : pair) & 15) ^ 8) - 8; }

// The innermost loops, where nearly all of the time goes. There is a version of them for each kind of vector
// instructions, which work on several numbers at once, and a plain one that runs on every processor.
//
// Every version keeps one promise: a result only depends on the numbers it is made of, never on how many
// others are worked out in the same call. So it makes no difference how the work is cut into pieces.
struct Instructions {
  std::string_view name;

  // The dot product of every row of weights with every row of inputs. The one of weights w and input i goes
  // to results[i * results_stride + w].
  void (*dots)(Rows weights, Rows inputs, std::size_t length, float* results, std::size_t results_stride);

  // The same for weights with 8 or 4 bits. The inputs always have 8. A row is some whole blocks long.
  void (*eight_bit_dots)(PackedRows weights, PackedRows inputs, std::size_t blocks, float* results,
                         std::size_t results_stride);
  void (*four_bit_dots)(PackedRows weights, PackedRows inputs, std::size_t blocks, float* results,
                        std::size_t results_stride);

  // Adds a mix of all rows of values to each row of results. A row of shares says how much of each value goes
  // into the result in the same place.
  void (*mix)(Rows shares, Rows values, std::size_t length, float* results, std::size_t results_stride);

  // Turns scores into shares, like cpu::softmax.
  void (*softmax)(float* scores, std::size_t count);

  // Multiplies every number by the activation function of its gate, like cpu::multiply_by_silu.
  void (*multiply_by_silu)(float* numbers, const float* gates, std::size_t count);
};

// All versions this processor can run, the fastest one first. The plain one is always there.
std::vector<const Instructions*> available_instructions();

// The version in use. That is the fastest one, unless another one was chosen.
const Instructions& instructions();

// Chooses a version by its name. Only call this while no model is running.
void set_instructions(std::string_view name);

}  // namespace homefire::cpu
