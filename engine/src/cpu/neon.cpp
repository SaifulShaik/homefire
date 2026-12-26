// Vector instructions of 64-bit ARM processors, such as Apple's.
#include "cpu/vectors.h"

#if defined(HOMEFIRE_NEON)
#include <arm_neon.h>

namespace homefire::cpu {
namespace {

// Eight numbers in two registers of four.
struct Neon {
  using Numbers = float32x4x2_t;
  static constexpr std::size_t lanes = 8;

  static Numbers zero() { return {vdupq_n_f32(0), vdupq_n_f32(0)}; }
  static Numbers all(float a) { return {vdupq_n_f32(a), vdupq_n_f32(a)}; }
  static Numbers load(const float* from) { return {vld1q_f32(from), vld1q_f32(from + 4)}; }
  static void store(float* to, Numbers a) {
    vst1q_f32(to, a.val[0]);
    vst1q_f32(to + 4, a.val[1]);
  }
  static Numbers multiply_add(Numbers a, Numbers b, Numbers sum) {
    return {vfmaq_f32(sum.val[0], a.val[0], b.val[0]), vfmaq_f32(sum.val[1], a.val[1], b.val[1])};
  }
  static Numbers add(Numbers a, Numbers b) { return {vaddq_f32(a.val[0], b.val[0]), vaddq_f32(a.val[1], b.val[1])}; }
  static Numbers multiply(Numbers a, Numbers b) {
    return {vmulq_f32(a.val[0], b.val[0]), vmulq_f32(a.val[1], b.val[1])};
  }
  static Numbers divide(Numbers a, Numbers b) { return {vdivq_f32(a.val[0], b.val[0]), vdivq_f32(a.val[1], b.val[1])}; }
  static Numbers larger(Numbers a, Numbers b) { return {vmaxq_f32(a.val[0], b.val[0]), vmaxq_f32(a.val[1], b.val[1])}; }
  static float sum(Numbers a) { return vaddvq_f32(vaddq_f32(a.val[0], a.val[1])); }
  static float largest(Numbers a) { return vmaxvq_f32(vmaxq_f32(a.val[0], a.val[1])); }

  static Numbers at_most(Numbers a, float limit) {
    return {vminq_f32(a.val[0], vdupq_n_f32(limit)), vminq_f32(a.val[1], vdupq_n_f32(limit))};
  }
  static Numbers at_least(Numbers a, float limit) {
    return {vmaxq_f32(a.val[0], vdupq_n_f32(limit)), vmaxq_f32(a.val[1], vdupq_n_f32(limit))};
  }
  static Numbers round(Numbers a) { return {vrndnq_f32(a.val[0]), vrndnq_f32(a.val[1])}; }
  static Numbers power_of_two(Numbers a) { return {power_of_two(a.val[0]), power_of_two(a.val[1])}; }

  // The 32 whole numbers of a block.
  using Block = int8x16x2_t;
  static Block load_eight_bit(const std::int8_t* from) { return {vld1q_s8(from), vld1q_s8(from + 16)}; }
  static Block load_four_bit(const std::int8_t* from) {
    const int8x16_t pairs = vld1q_s8(from);
    // Moving the lower half up and back down fills the bits above it with its sign.
    return {vshrq_n_s8(vshlq_n_s8(pairs, 4), 4), vshrq_n_s8(pairs, 4)};
  }
  // The dot product of two blocks, in eight parts.
  static Numbers dot(Block a, Block b) { return {dot(a.val[0], b.val[0]), dot(a.val[1], b.val[1])}; }

 private:
  static float32x4_t dot(int8x16_t a, int8x16_t b) {
#if defined(__ARM_FEATURE_DOTPROD)
    return vcvtq_f32_s32(vdotq_s32(vdupq_n_s32(0), a, b));
#else
    const int32x4_t low = vpaddlq_s16(vmull_s8(vget_low_s8(a), vget_low_s8(b)));
    return vcvtq_f32_s32(vpadalq_s16(low, vmull_high_s8(a, b)));
#endif
  }
  // A float keeps its power of two, plus 127, in the bits from number 23 on.
  static float32x4_t power_of_two(float32x4_t a) {
    return vreinterpretq_f32_s32(vshlq_n_s32(vaddq_s32(vcvtq_s32_f32(a), vdupq_n_s32(127)), 23));
  }
};

}  // namespace

constexpr Instructions neon = {"neon", vectors::dots<Neon>, vectors::packed_dots<Neon, false>,
                              vectors::packed_dots<Neon, true>, vectors::mix<Neon>, vectors::softmax<Neon>,
                              vectors::multiply_by_silu<Neon>};

}  // namespace homefire::cpu
#endif
