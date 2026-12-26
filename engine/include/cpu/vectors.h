#pragma once

// The innermost loops for processors with vector instructions. They are written only once, for any type V that
// holds a few numbers side by side. neon.cpp and avx2.cpp say what V is on their processors.
//
// Don't use anything from the standard library in here. avx2.cpp is compiled for newer processors, and the
// linker could pick its copy of a shared function for the whole program, which then crashes on older ones.

#include "cpu/instructions.h"

#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
#define HOMEFIRE_AVX2
#elif defined(__aarch64__) || defined(_M_ARM64)
#define HOMEFIRE_NEON
#endif

namespace homefire::cpu {

extern const Instructions avx2;
extern const Instructions neon;

namespace vectors {

// Loads the last few numbers of a row, with something harmless behind them.
template <class V>
typename V::Numbers load_rest(const float* from, std::size_t count, float behind = 0) {
  float padded[V::lanes];
  for (std::size_t i = 0; i < V::lanes; ++i) padded[i] = i < count ? from[i] : behind;
  return V::load(padded);
}

template <class V>
void store_rest(float* to, typename V::Numbers numbers, std::size_t count) {
  float padded[V::lanes];
  V::store(padded, numbers);
  for (std::size_t i = 0; i < count; ++i) to[i] = padded[i];
}

// The dot products of a few rows of weights with a few inputs, all at the same time. The processor starts new
// additions long before the earlier ones are done, so with a single sum it would mostly be waiting. And
// each number that comes from memory is used several times.
template <class V, std::size_t weight_rows, std::size_t input_rows>
void tile(Rows weights, Rows inputs, std::size_t length, float* results, std::size_t results_stride) {
  typename V::Numbers sums[weight_rows][input_rows];
  for (auto& row : sums) {
    for (auto& sum : row) sum = V::zero();
  }
  const auto add = [&](std::size_t column, auto load) {
    typename V::Numbers input[input_rows];
    for (std::size_t i = 0; i < input_rows; ++i) input[i] = load(inputs.first + i * inputs.stride + column);
    for (std::size_t w = 0; w < weight_rows; ++w) {
      const typename V::Numbers weight = load(weights.first + w * weights.stride + column);
      for (std::size_t i = 0; i < input_rows; ++i) sums[w][i] = V::multiply_add(weight, input[i], sums[w][i]);
    }
  };
  std::size_t column = 0;
  for (; column + V::lanes <= length; column += V::lanes) add(column, V::load);
  if (column < length) add(column, [&](const float* from) { return load_rest<V>(from, length - column); });
  for (std::size_t w = 0; w < weight_rows; ++w) {
    for (std::size_t i = 0; i < input_rows; ++i) results[i * results_stride + w] = V::sum(sums[w][i]);
  }
}

// A few rows of weights with all inputs, while these weights are still in the cache.
template <class V, std::size_t weight_rows>
void strip(Rows weights, std::size_t w, Rows inputs, std::size_t length, float* results, std::size_t results_stride) {
  weights.first += w * weights.stride;
  results += w;
  std::size_t i = 0;
  const auto rest = [&] { return Rows{inputs.first + i * inputs.stride, inputs.count - i, inputs.stride}; };
  for (; i + 2 <= inputs.count; i += 2) {
    tile<V, weight_rows, 2>(weights, rest(), length, results + i * results_stride, results_stride);
  }
  if (i < inputs.count) tile<V, weight_rows, 1>(weights, rest(), length, results + i * results_stride, results_stride);
}

template <class V>
void dots(Rows weights, Rows inputs, std::size_t length, float* results, std::size_t results_stride) {
  std::size_t w = 0;
  // A single input means that every row of weights comes from memory and is used only once. The memory is
  // fastest with few rows at a time.
  if (inputs.count > 1) {
    for (; w + 4 <= weights.count; w += 4) strip<V, 4>(weights, w, inputs, length, results, results_stride);
  }
  for (; w + 2 <= weights.count; w += 2) strip<V, 2>(weights, w, inputs, length, results, results_stride);
  if (w < weights.count) strip<V, 1>(weights, w, inputs, length, results, results_stride);
}

// The same for weights with 8 or 4 bits. The products of whole numbers are added up exactly, and only the sums
// of each block become ordinary numbers.
template <class V, bool four_bit, std::size_t weight_rows, std::size_t input_rows>
void packed_tile(PackedRows weights, PackedRows inputs, std::size_t blocks, float* results, std::size_t results_stride) {
  constexpr std::size_t bytes = four_bit ? block_length / 2 : block_length;
  typename V::Numbers sums[weight_rows][input_rows];
  for (auto& row : sums) {
    for (auto& sum : row) sum = V::zero();
  }
  for (std::size_t block = 0; block < blocks; ++block) {
    typename V::Block input[input_rows];
    for (std::size_t i = 0; i < input_rows; ++i) {
      input[i] = V::load_eight_bit(inputs.values + (i * blocks + block) * block_length);
    }
    for (std::size_t w = 0; w < weight_rows; ++w) {
      const std::int8_t* const from = weights.values + (w * blocks + block) * bytes;
      const typename V::Block weight = four_bit ? V::load_four_bit(from) : V::load_eight_bit(from);
      const float scale = weights.scales[w * blocks + block];
      for (std::size_t i = 0; i < input_rows; ++i) {
        sums[w][i] = V::multiply_add(V::dot(weight, input[i]), V::all(scale * inputs.scales[i * blocks + block]), sums[w][i]);
      }
    }
  }
  for (std::size_t w = 0; w < weight_rows; ++w) {
    for (std::size_t i = 0; i < input_rows; ++i) results[i * results_stride + w] = V::sum(sums[w][i]);
  }
}

template <class V, bool four_bit, std::size_t weight_rows>
void packed_strip(PackedRows weights, std::size_t w, PackedRows inputs, std::size_t blocks, float* results,
                  std::size_t results_stride) {
  weights.values += w * blocks * (four_bit ? block_length / 2 : block_length);
  weights.scales += w * blocks;
  results += w;
  std::size_t i = 0;
  const auto rest = [&] {
    return PackedRows{inputs.values + i * blocks * block_length, inputs.scales + i * blocks, inputs.count - i};
  };
  for (; i + 2 <= inputs.count; i += 2) {
    packed_tile<V, four_bit, weight_rows, 2>(weights, rest(), blocks, results + i * results_stride, results_stride);
  }
  if (i < inputs.count) {
    packed_tile<V, four_bit, weight_rows, 1>(weights, rest(), blocks, results + i * results_stride, results_stride);
  }
}

template <class V, bool four_bit>
void packed_dots(PackedRows weights, PackedRows inputs, std::size_t blocks, float* results, std::size_t results_stride) {
  std::size_t w = 0;
  if (inputs.count > 1) {
    for (; w + 4 <= weights.count; w += 4) packed_strip<V, four_bit, 4>(weights, w, inputs, blocks, results, results_stride);
  }
  for (; w + 2 <= weights.count; w += 2) packed_strip<V, four_bit, 2>(weights, w, inputs, blocks, results, results_stride);
  if (w < weights.count) packed_strip<V, four_bit, 1>(weights, w, inputs, blocks, results, results_stride);
}

// Mixes rows of values into a part of a result that is a few vectors wide. The sums stay in registers all along.
template <class V, std::size_t width>
void mix_part(const float* shares, Rows values, float* result) {
  typename V::Numbers sums[width];
  for (std::size_t i = 0; i < width; ++i) sums[i] = V::load(result + i * V::lanes);
  for (std::size_t v = 0; v < values.count; ++v) {
    const auto share = V::all(shares[v]);
    const float* const value = values.first + v * values.stride;
    for (std::size_t i = 0; i < width; ++i) sums[i] = V::multiply_add(share, V::load(value + i * V::lanes), sums[i]);
  }
  for (std::size_t i = 0; i < width; ++i) V::store(result + i * V::lanes, sums[i]);
}

template <class V>
void mix(Rows shares, Rows values, std::size_t length, float* results, std::size_t results_stride) {
  // The values of a long chat don't fit into the fastest cache. So all results take what they need from some
  // of them before the next ones are fetched.
  constexpr std::size_t block = 64;
  for (std::size_t first = 0; first < values.count; first += block) {
    const std::size_t left = values.count - first;
    const Rows some = {values.first + first * values.stride, left < block ? left : block, values.stride};
    for (std::size_t r = 0; r < shares.count; ++r) {
      const float* const share = shares.first + r * shares.stride + first;
      float* const result = results + r * results_stride;
      const auto from = [&](std::size_t column) { return Rows{some.first + column, some.count, some.stride}; };
      std::size_t column = 0;
      for (; column + 8 * V::lanes <= length; column += 8 * V::lanes) {
        mix_part<V, 8>(share, from(column), result + column);
      }
      for (; column + V::lanes <= length; column += V::lanes) mix_part<V, 1>(share, from(column), result + column);
      for (; column < length; ++column) {
        for (std::size_t v = 0; v < some.count; ++v) result[column] += share[v] * some.first[v * some.stride + column];
      }
    }
  }
}

template <class V>
typename V::Numbers exponential(typename V::Numbers x) {
  // Beyond these limits the power of two below turns the result into 0 or infinity.
  x = V::at_least(V::at_most(x, 88.72f), -88.02f);
  // e^x is 2^n * e^r, with a whole number n and an r between -0.35 and 0.35. ln 2 comes in two parts, because
  // a single float isn't exact enough for it.
  const auto n = V::round(V::multiply(x, V::all(1.44269504f)));
  auto r = V::multiply_add(n, V::all(-6.9313812256e-01f), x);
  r = V::multiply_add(n, V::all(-9.0580006145e-06f), r);
  // For such a small r, the first terms of 1 + r + r^2/2! + r^3/3! + ... are as exact as a float can be.
  constexpr float terms[] = {1.0f / 720, 1.0f / 120, 1.0f / 24, 1.0f / 6, 1.0f / 2, 1.0f, 1.0f};
  auto sum = V::all(1.0f / 5040);
  for (const float term : terms) sum = V::multiply_add(sum, r, V::all(term));
  return V::multiply(sum, V::power_of_two(n));
}

template <class V>
void softmax(float* scores, std::size_t count) {
  const std::size_t rest = count % V::lanes;
  const std::size_t whole = count - rest;
  // Only differences between scores matter. Making the largest one 0 keeps e^x from overflowing.
  auto largest = load_rest<V>(scores + whole, rest, scores[0]);
  for (std::size_t i = 0; i < whole; i += V::lanes) largest = V::larger(largest, V::load(scores + i));
  const auto minus_largest = V::all(-V::largest(largest));

  auto sums = V::zero();
  for (std::size_t i = 0; i < whole; i += V::lanes) {
    const auto power = exponential<V>(V::add(V::load(scores + i), minus_largest));
    V::store(scores + i, power);
    sums = V::add(sums, power);
  }
  if (rest > 0) {
    store_rest<V>(scores + whole, exponential<V>(V::add(load_rest<V>(scores + whole, rest), minus_largest)), rest);
    sums = V::add(sums, load_rest<V>(scores + whole, rest));
  }
  const auto sum = V::all(V::sum(sums));
  for (std::size_t i = 0; i < whole; i += V::lanes) V::store(scores + i, V::divide(V::load(scores + i), sum));
  store_rest<V>(scores + whole, V::divide(load_rest<V>(scores + whole, rest), sum), rest);
}

template <class V>
void multiply_by_silu(float* numbers, const float* gates, std::size_t count) {
  const auto result = [](typename V::Numbers number, typename V::Numbers gate) {
    const auto one = V::all(1);
    return V::multiply(number, V::divide(gate, V::add(one, exponential<V>(V::multiply(gate, V::all(-1))))));
  };
  std::size_t i = 0;
  for (; i + V::lanes <= count; i += V::lanes) V::store(numbers + i, result(V::load(numbers + i), V::load(gates + i)));
  const std::size_t rest = count - i;
  store_rest<V>(numbers + i, result(load_rest<V>(numbers + i, rest), load_rest<V>(gates + i, rest)), rest);
}

}  // namespace vectors
}  // namespace homefire::cpu
