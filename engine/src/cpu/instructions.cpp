#include "cpu/instructions.h"

#include "core/error.h"
#include "cpu/vectors.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>

namespace homefire::cpu {
namespace {

float plain_dot(const float* a, const float* b, std::size_t length) {
  // Sixteen sums side by side instead of one. Rounding errors stay smaller that way, because each sum takes
  // in fewer numbers, and most compilers find some vector instructions for it by themselves.
  constexpr std::size_t lanes = 16;
  std::array<float, lanes> sums{};
  const std::size_t in_lanes = length - length % lanes;
  for (std::size_t i = 0; i < in_lanes; i += lanes) {
    for (std::size_t lane = 0; lane < lanes; ++lane) sums[lane] += a[i + lane] * b[i + lane];
  }
  float sum = 0;
  for (std::size_t i = in_lanes; i < length; ++i) sum += a[i] * b[i];
  for (const float part : sums) sum += part;
  return sum;
}

void plain_dots(Rows weights, Rows inputs, std::size_t length, float* results, std::size_t results_stride) {
  // Weights in the outer loop: each row of them is used for all inputs while it is still in the cache.
  for (std::size_t w = 0; w < weights.count; ++w) {
    for (std::size_t i = 0; i < inputs.count; ++i) {
      results[i * results_stride + w] =
          plain_dot(weights.first + w * weights.stride, inputs.first + i * inputs.stride, length);
    }
  }
}

template <bool four_bit>
void plain_packed_dots(PackedRows weights, PackedRows inputs, std::size_t blocks, float* results,
                       std::size_t results_stride) {
  constexpr std::size_t bytes = four_bit ? block_length / 2 : block_length;
  std::vector<std::int8_t> row(blocks * block_length);
  for (std::size_t w = 0; w < weights.count; ++w) {
    const std::int8_t* const packed = weights.values + w * blocks * bytes;
    for (std::size_t i = 0; i < row.size(); ++i) {
      const std::size_t place = i % block_length;
      row[i] = four_bit ? static_cast<std::int8_t>(four_bits(packed[i / block_length * bytes + place % bytes], place >= bytes))
                        : packed[i];
    }
    for (std::size_t i = 0; i < inputs.count; ++i) {
      const std::int8_t* const input = inputs.values + i * blocks * block_length;
      float sum = 0;
      for (std::size_t block = 0; block < blocks; ++block) {
        int whole = 0;
        for (std::size_t k = block * block_length; k < (block + 1) * block_length; ++k) whole += row[k] * input[k];
        sum += static_cast<float>(whole) * (weights.scales[w * blocks + block] * inputs.scales[i * blocks + block]);
      }
      results[i * results_stride + w] = sum;
    }
  }
}

void plain_mix(Rows shares, Rows values, std::size_t length, float* results, std::size_t results_stride) {
  for (std::size_t r = 0; r < shares.count; ++r) {
    float* const result = results + r * results_stride;
    for (std::size_t v = 0; v < values.count; ++v) {
      const float share = shares.first[r * shares.stride + v];
      const float* const value = values.first + v * values.stride;
      for (std::size_t i = 0; i < length; ++i) result[i] += share * value[i];
    }
  }
}

void plain_softmax(float* scores, std::size_t count) {
  // Only differences between scores matter. Making the largest one 0 keeps e^x from overflowing.
  const float largest = *std::max_element(scores, scores + count);
  float sum = 0;
  for (std::size_t i = 0; i < count; ++i) {
    scores[i] = std::exp(scores[i] - largest);
    sum += scores[i];
  }
  for (std::size_t i = 0; i < count; ++i) scores[i] /= sum;
}

void plain_multiply_by_silu(float* numbers, const float* gates, std::size_t count) {
  for (std::size_t i = 0; i < count; ++i) numbers[i] *= gates[i] / (1.0f + std::exp(-gates[i]));
}

constexpr Instructions plain = {"plain", plain_dots, plain_packed_dots<false>, plain_packed_dots<true>, plain_mix, plain_softmax, plain_multiply_by_silu};

const Instructions*& chosen() {
  static const Instructions* choice = available_instructions().front();
  return choice;
}

}  // namespace

std::vector<const Instructions*> available_instructions() {
  std::vector<const Instructions*> result;
#if defined(HOMEFIRE_AVX2)
  // Also asks whether the system saves the wide registers when it switches between programs.
  if (__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma")) result.push_back(&avx2);
#endif
#if defined(HOMEFIRE_NEON)
  result.push_back(&neon);  // part of every 64-bit ARM processor
#endif
  result.push_back(&plain);
  return result;
}

const Instructions& instructions() { return *chosen(); }

void set_instructions(std::string_view name) {
  std::string names;
  for (const Instructions* version : available_instructions()) {
    if (version->name == name) {
      chosen() = version;
      return;
    }
    names += (names.empty() ? "" : ", ") + std::string(version->name);
  }
  throw Error(std::format("This processor can't use \"{}\" instructions. It has: {}.", name, names));
}

}  // namespace homefire::cpu
