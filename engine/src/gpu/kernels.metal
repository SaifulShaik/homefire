// The programs that run on the graphics chip. gpu.mm starts them.
#include <metal_stdlib>
using namespace metal;

struct Sizes {
  uint columns;  // that count
  uint stride;   // of the inputs, in numbers
  uint out_stride;
  uint blocks;   // in each row of weights
  float epsilon;
  uint first_row;  // of the inputs
};

// Ways to read 4 weights. A block has 8 of these.
struct FloatWeights {
  using Values = float4;
  static float4 read(device const Values* values, uint block, uint i) { return values[block * 8 + i]; }
  static float scale(device const float*, uint) { return 1; }
};
struct EightBitWeights {
  using Values = packed_char4;
  static float4 read(device const Values* values, uint block, uint i) { return float4(char4(values[block * 8 + i])); }
  static float scale(device const float* scales, uint block) { return scales[block]; }
};
// Each byte holds a number of the first half of the block in its low bits, and one of the second half above it.
struct FourBitWeights {
  using Values = packed_char4;
  static float4 read(device const Values* values, uint block, uint i) {
    const char4 bytes = char4(values[block * 4 + i % 4]);
    return float4((i < 4 ? bytes << 4 : bytes) >> 4);
  }
  static float scale(device const float* scales, uint block) { return scales[block]; }
};

// One row of weights with 1 or 4 rows of inputs. Doing 4 together means reading the weights only once. The number is
// known when this is translated, because then all sums can stay in registers. That is a lot faster.
template <typename Weights, uint together>
kernel void multiply(constant Sizes& sizes [[buffer(0)]], device const typename Weights::Values* values [[buffer(1)]],
                     device const float* scales [[buffer(2)]], device const float4* inputs [[buffer(3)]],
                     device float* outputs [[buffer(4)]], uint2 at [[thread_position_in_grid]]) {
  const uint first = sizes.first_row + at.y * together, stride = sizes.stride / 4;
  float4 sums = 0;
  for (uint b = 0; b < sizes.blocks; ++b) {
    const uint block = at.x * sizes.blocks + b;
    float4 parts[together];
    #pragma unroll
    for (uint t = 0; t < together; ++t) parts[t] = 0;
    #pragma unroll
    for (uint i = 0; i < 8; ++i) {
      const float4 weights = Weights::read(values, block, i);
      #pragma unroll
      for (uint t = 0; t < together; ++t) parts[t] = fma(weights, inputs[(first + t) * stride + b * 8 + i], parts[t]);
    }
    const float scale = Weights::scale(scales, block);
    #pragma unroll
    for (uint t = 0; t < together; ++t) sums[t] = fma(scale, parts[t].x + parts[t].y + (parts[t].z + parts[t].w), sums[t]);
  }
  #pragma unroll
  for (uint t = 0; t < together; ++t) outputs[(first + t) * sizes.out_stride + at.x] = sums[t];
}
#define MULTIPLY(name, Weights, together) \
  template [[host_name(name)]] kernel void multiply<Weights, together>(constant Sizes&, device const Weights::Values*, device const float*, device const float4*, device float*, uint2);
MULTIPLY("multiply_32_1", FloatWeights, 1)
MULTIPLY("multiply_32_4", FloatWeights, 4)
MULTIPLY("multiply_8_1", EightBitWeights, 1)
MULTIPLY("multiply_8_4", EightBitWeights, 4)
MULTIPLY("multiply_4_1", FourBitWeights, 1)
MULTIPLY("multiply_4_4", FourBitWeights, 4)

kernel void rms_norm(constant Sizes& sizes [[buffer(0)]], device const float4* inputs [[buffer(1)]],
                     device const float4* weights [[buffer(2)]], device float4* outputs [[buffer(3)]],
                     uint row [[thread_position_in_grid]]) {
  const uint length = sizes.stride / 4;
  inputs += row * length;
  outputs += row * length;
  float4 squares = 0;
  for (uint i = 0; i < length; ++i) squares = fma(inputs[i], inputs[i], squares);
  const float mean = (squares.x + squares.y + (squares.z + squares.w)) / float(sizes.columns);
  const float scale = 1 / sqrt(mean + sizes.epsilon);
  for (uint i = 0; i < length; ++i) outputs[i] = inputs[i] * scale * weights[i];
}

kernel void multiply_by_silu(device float4* numbers [[buffer(1)]], device const float4* gates [[buffer(2)]],
                             uint i [[thread_position_in_grid]]) {
  numbers[i] *= gates[i] / (1 + exp(-gates[i]));
}

kernel void add(device float4* sum [[buffer(1)]], device const float4* other [[buffer(2)]], uint i [[thread_position_in_grid]]) {
  sum[i] += other[i];
}
