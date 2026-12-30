// The programs that run on the graphics chip. gpu.mm starts them.
#include <metal_stdlib>
using namespace metal;

struct Sizes {
  uint columns;  // that count
  uint stride;   // of the inputs, in numbers
  uint out_stride;
  uint blocks;   // in each row of weights
  float epsilon;
  uint first_token;
  uint weight_rows;
  uint width;  // of all keys of a token together, or of one head
  uint heads;
  uint key_value_heads;
  uint layer;  // where its numbers begin in a block of the cache
};

// Ways to read the weights. A block has 32 of them. `read` gives 4. A `Half` holds 16, still packed, and comes with one
// large access to the memory, which is faster than four small ones.
struct FloatWeights {
  using Values = float4;
  using Half = float4x4;
  static float4 read(device const Values* values, uint block, uint i) { return values[block * 8 + i]; }
  static Half read_half(device const Values* values, uint block, uint part) {
    values += block * 8 + part * 4;
    return Half(values[0], values[1], values[2], values[3]);
  }
  static float4 unpack(Half numbers, uint i) { return numbers[i]; }
  static float scale(device const float*, uint) { return 1; }
};
struct EightBitWeights {
  using Values = char4;
  using Half = uint4;
  static float4 read(device const Values* values, uint block, uint i) { return float4(values[block * 8 + i]); }
  static Half read_half(device const Values* values, uint block, uint part) {
    return reinterpret_cast<device const uint4*>(values)[block * 2 + part];
  }
  static float4 unpack(Half numbers, uint i) { return float4(as_type<char4>(numbers[i])); }
  static float scale(device const float* scales, uint block) { return scales[block]; }
};
// Each byte holds a number of the first half of the block in its low bits, and one of the second half above it.
struct FourBitWeights {
  using Values = char4;
  using Half = uint4;
  static float4 read(device const Values* values, uint block, uint i) {
    const char4 bytes = values[block * 4 + i % 4];
    return float4((i < 4 ? bytes << 4 : bytes) >> 4);
  }
  static Half read_half(device const Values* values, uint block, uint part) {
    const uint4 bytes = reinterpret_cast<device const uint4*>(values)[block];
    return part == 0 ? bytes << 4 : bytes;
  }
  static float4 unpack(Half numbers, uint i) { return float4(as_type<char4>(numbers[i]) >> 4); }
  static float scale(device const float* scales, uint block) { return scales[block]; }
};

// The sum over a row is cut into 8 pieces of neighbouring blocks. Each piece is added up by itself, column after
// column, and then the pieces are added one after the other. The matrix units use that order within a piece too. So
// both programs below round in the same way and give exactly the same.
constant uint pieces = 8;

// One token. A group of 32 threads works out 4 numbers of the result, each thread one piece of one of them. With
// fewer threads, the chip would mostly wait for one addition to finish before it can start the next.
template <typename Weights>
kernel void multiply_one(constant Sizes& sizes [[buffer(0)]], device const typename Weights::Values* values [[buffer(1)]],
                         device const float* scales [[buffer(2)]], device const float4* input [[buffer(3)]],
                         device float* output [[buffer(4)]], threadgroup float* shared [[threadgroup(0)]],
                         uint2 group [[threadgroup_position_in_grid]], uint member [[thread_index_in_threadgroup]]) {
  const uint row = group.x * 4 + member / pieces, piece = member % pieces;
  const uint length = (sizes.blocks + pieces - 1) / pieces, end = min((piece + 1) * length, sizes.blocks);
  float sum = 0;
  // The last group may have rows that don't exist. What it writes for them lands in the empty rest of the table.
  for (uint b = piece * length; b < end && row < sizes.weight_rows; ++b) {
    const uint block = row * sizes.blocks + b;
    const float scale = Weights::scale(scales, block);
    #pragma unroll
    for (uint part = 0; part < 2; ++part) {
      const typename Weights::Half half_block = Weights::read_half(values, block, part);
      #pragma unroll
      for (uint i = 0; i < 4; ++i) {
        const float4 weights = scale * Weights::unpack(half_block, i), numbers = input[b * 8 + part * 4 + i];
        sum = fma(numbers.x, weights.x, sum);
        sum = fma(numbers.y, weights.y, sum);
        sum = fma(numbers.z, weights.z, sum);
        sum = fma(numbers.w, weights.w, sum);
      }
    }
  }
  shared[member] = sum;
  simdgroup_barrier(mem_flags::mem_threadgroup);
  if (piece > 0) return;
  for (uint i = 1; i < pieces; ++i) sum += shared[member + i];
  output[row] = sum;
}

// Several tokens. Apple's chips have units that multiply tables of 8 x 8 numbers, for 32 threads together. Such a
// group works out 8 columns of the result, for `eights` times 8 tokens.
template <typename Weights, uint eights>
kernel void multiply_many(constant Sizes& sizes [[buffer(0)]], device const typename Weights::Values* values [[buffer(1)]],
                          device const float* scales [[buffer(2)]], device const float* inputs [[buffer(3)]],
                          device float* outputs [[buffer(4)]], threadgroup float* unpacked [[threadgroup(0)]],
                          uint2 group [[threadgroup_position_in_grid]], uint member [[thread_index_in_threadgroup]]) {
  const uint first_row = group.x * 8, first_token = sizes.first_token + group.y * eights * 8;
  // Each thread unpacks 8 weights of each block.
  const uint row = member / 4, part = member % 4, length = (sizes.blocks + pieces - 1) / pieces;
  simdgroup_float8x8 totals[eights];
  #pragma unroll
  for (uint t = 0; t < eights; ++t) totals[t] = simdgroup_float8x8(0);
  for (uint start = 0; start < sizes.blocks; start += length) {
    simdgroup_float8x8 sums[eights];
    #pragma unroll
    for (uint t = 0; t < eights; ++t) sums[t] = simdgroup_float8x8(0);
    for (uint b = start; b < min(start + length, sizes.blocks); ++b) {
      float4 low = 0, high = 0;
      if (first_row + row < sizes.weight_rows) {
        const uint block = (first_row + row) * sizes.blocks + b;
        const float scale = Weights::scale(scales, block);
        low = scale * Weights::read(values, block, part * 2);
        high = scale * Weights::read(values, block, part * 2 + 1);
      }
      #pragma unroll
      for (uint i = 0; i < 4; ++i) {
        unpacked[(part * 8 + i) * 8 + row] = low[i];
        unpacked[(part * 8 + i + 4) * 8 + row] = high[i];
      }
      simdgroup_barrier(mem_flags::mem_threadgroup);
      #pragma unroll
      for (uint i = 0; i < 4; ++i) {
        simdgroup_float8x8 weights;
        simdgroup_load(weights, unpacked + i * 64, 8);
        #pragma unroll
        for (uint t = 0; t < eights; ++t) {
          simdgroup_float8x8 numbers;
          simdgroup_load(numbers, inputs + (first_token + t * 8) * sizes.stride + b * 32 + i * 8, sizes.stride);
          simdgroup_multiply_accumulate(sums[t], numbers, weights, sums[t]);
        }
      }
      simdgroup_barrier(mem_flags::mem_threadgroup);
    }
    // These tables can't be added directly. Multiplying one by 1 while adding does the same.
    #pragma unroll
    for (uint t = 0; t < eights; ++t) simdgroup_multiply_accumulate(totals[t], sums[t], simdgroup_float8x8(1), totals[t]);
  }
  #pragma unroll
  for (uint t = 0; t < eights; ++t) simdgroup_store(totals[t], outputs + (first_token + t * 8) * sizes.out_stride + first_row, sizes.out_stride);
}

#define MULTIPLY(bits, Weights) \
  template [[host_name("multiply_" bits "_one")]] kernel void multiply_one<Weights>(constant Sizes&, device const Weights::Values*, device const float*, device const float4*, device float*, threadgroup float*, uint2, uint); \
  template [[host_name("multiply_" bits "_8")]] kernel void multiply_many<Weights, 1>(constant Sizes&, device const Weights::Values*, device const float*, device const float*, device float*, threadgroup float*, uint2, uint); \
  template [[host_name("multiply_" bits "_32")]] kernel void multiply_many<Weights, 4>(constant Sizes&, device const Weights::Values*, device const float*, device const float*, device float*, threadgroup float*, uint2, uint);
MULTIPLY("32", FloatWeights)
MULTIPLY("8", EightBitWeights)
MULTIPLY("4", FourBitWeights)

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

// Number i of each head is paired with number i + half. See model/rotary.h.
kernel void rotate(constant Sizes& sizes [[buffer(0)]], device float4* numbers [[buffer(1)]], device const float4* cosines [[buffer(2)]],
                   device const float4* sines [[buffer(3)]], uint2 at [[thread_position_in_grid]]) {
  const uint half_head = sizes.width / 8, head = at.x / half_head, i = at.x % half_head;
  device float4& first = numbers[at.y * sizes.stride / 4 + head * half_head * 2 + i];
  device float4& second = (&first)[half_head];
  const float4 a = first, b = second, cosine = cosines[at.y * sizes.out_stride / 4 + i], sine = sines[at.y * sizes.out_stride / 4 + i];
  first = a * cosine - b * sine;
  second = b * cosine + a * sine;
}

constant uint cache_block = 16;  // tokens, as in kv/cache.h

// A new token of a text: where the text's list of blocks begins, and its position in the text.
struct Row {
  uint first_block;
  uint position;
};
struct Block {
  device float* numbers;
};

kernel void remember(constant Sizes& sizes [[buffer(0)]], device const float4* keys [[buffer(1)]], device const float4* values [[buffer(2)]],
                     device const Row* rows [[buffer(3)]], device const Block* blocks [[buffer(4)]], uint2 at [[thread_position_in_grid]]) {
  const Row row = rows[at.y];
  device float4* to = reinterpret_cast<device float4*>(blocks[row.first_block + row.position / cache_block].numbers + sizes.layer +
                                                       row.position % cache_block * sizes.width) + at.x;
  to[0] = keys[at.y * sizes.stride / 4 + at.x];
  to[cache_block * sizes.width / 4] = values[at.y * sizes.stride / 4 + at.x];
}

// One head of one token. The 32 threads of a group share the blocks of the cache between them. The softmax happens on
// the way: each thread knows its highest score so far, and when a higher one comes, everything before it shrinks.
template <uint head_size>
kernel void attend(constant Sizes& sizes [[buffer(0)]], device const float4* queries [[buffer(1)]], device const Row* rows [[buffer(2)]],
                   device const Block* blocks [[buffer(3)]], device float4* mixed [[buffer(4)]],
                   uint2 at [[threadgroup_position_in_grid]], uint member [[thread_index_in_threadgroup]]) {
  constexpr uint parts = head_size / 4;
  const Row row = rows[at.y];
  const uint tokens = row.position + 1, place = at.y * sizes.stride / 4 + at.x * parts;
  const uint shared_head = at.x * sizes.key_value_heads / sizes.heads * head_size;
  const float to_scale = 1 / sqrt(float(head_size));
  float4 query[parts], sums[parts];
  #pragma unroll
  for (uint p = 0; p < parts; ++p) {
    query[p] = queries[place + p];
    sums[p] = 0;
  }
  float highest = -INFINITY, total = 0;
  for (uint b = member; b * cache_block < tokens; b += 32) {
    device const float4* keys = reinterpret_cast<device const float4*>(blocks[row.first_block + b].numbers + sizes.layer + shared_head);
    device const float4* values = keys + cache_block * sizes.width / 4;
    for (uint i = 0; i < min(cache_block, tokens - b * cache_block); ++i) {
      float4 products = 0;
      #pragma unroll
      for (uint p = 0; p < parts; ++p) products = fma(query[p], keys[i * sizes.width / 4 + p], products);
      const float score = (products.x + products.y + (products.z + products.w)) * to_scale;
      const float shrink = score > highest ? exp(highest - score) : 1, share = score > highest ? 1 : exp(score - highest);
      highest = max(highest, score);
      total = total * shrink + share;
      #pragma unroll
      for (uint p = 0; p < parts; ++p) sums[p] = fma(values[i * sizes.width / 4 + p], share, sums[p] * shrink);
    }
  }
  // The same once more, between the threads.
  const float shrink = exp(highest - simd_max(highest));
  total = simd_sum(total * shrink);
  #pragma unroll
  for (uint p = 0; p < parts; ++p) {
    const float4 sum = simd_sum(sums[p] * shrink);
    if (member == 0) mixed[place + p] = sum / total;
  }
}
#define ATTEND(size) \
  template [[host_name("attend_" #size)]] kernel void attend<size>(constant Sizes&, device const float4*, device const Row*, device const Block*, device float4*, uint2, uint);
ATTEND(8)
ATTEND(32)
ATTEND(64)
ATTEND(128)
