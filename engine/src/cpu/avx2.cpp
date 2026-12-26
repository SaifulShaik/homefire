// Vector instructions of most Intel and AMD processors since about 2013. This file alone is compiled for them,
// and nothing in it runs before instructions.cpp has asked whether the processor has them.
#include "cpu/vectors.h"

#if defined(HOMEFIRE_AVX2)
#include <immintrin.h>

namespace homefire::cpu {
namespace {

// Eight numbers in one register.
struct Avx2 {
  using Numbers = __m256;
  static constexpr std::size_t lanes = 8;

  static Numbers zero() { return _mm256_setzero_ps(); }
  static Numbers all(float a) { return _mm256_set1_ps(a); }
  static Numbers load(const float* from) { return _mm256_loadu_ps(from); }
  static void store(float* to, Numbers a) { _mm256_storeu_ps(to, a); }
  static Numbers add(Numbers a, Numbers b) { return _mm256_add_ps(a, b); }
  static Numbers multiply(Numbers a, Numbers b) { return _mm256_mul_ps(a, b); }
  static Numbers divide(Numbers a, Numbers b) { return _mm256_div_ps(a, b); }
  static Numbers larger(Numbers a, Numbers b) { return _mm256_max_ps(a, b); }
  static Numbers multiply_add(Numbers a, Numbers b, Numbers sum) { return _mm256_fmadd_ps(a, b, sum); }
  static float sum(Numbers a) {
    const __m128 four = _mm_add_ps(_mm256_castps256_ps128(a), _mm256_extractf128_ps(a, 1));
    const __m128 two = _mm_add_ps(four, _mm_movehl_ps(four, four));
    return _mm_cvtss_f32(_mm_add_ss(two, _mm_movehdup_ps(two)));
  }
  static float largest(Numbers a) {
    const __m128 four = _mm_max_ps(_mm256_castps256_ps128(a), _mm256_extractf128_ps(a, 1));
    const __m128 two = _mm_max_ps(four, _mm_movehl_ps(four, four));
    return _mm_cvtss_f32(_mm_max_ss(two, _mm_movehdup_ps(two)));
  }

  // If one of the two isn't a number, these instructions return the second one. So `a` has to be the second,
  // or a broken result would look like a good one.
  static Numbers at_most(Numbers a, float limit) { return _mm256_min_ps(_mm256_set1_ps(limit), a); }
  static Numbers at_least(Numbers a, float limit) { return _mm256_max_ps(_mm256_set1_ps(limit), a); }
  static Numbers round(Numbers a) { return _mm256_round_ps(a, _MM_FROUND_TO_NEAREST_INT | _MM_FROUND_NO_EXC); }
  // A float keeps its power of two, plus 127, in the bits from number 23 on.
  static Numbers power_of_two(Numbers a) {
    return _mm256_castsi256_ps(_mm256_slli_epi32(_mm256_add_epi32(_mm256_cvtps_epi32(a), _mm256_set1_epi32(127)), 23));
  }

  // The 32 whole numbers of a block.
  using Block = __m256i;
  static Block load_eight_bit(const std::int8_t* from) { return _mm256_loadu_si256(reinterpret_cast<const Block*>(from)); }
  static Block load_four_bit(const std::int8_t* from) {
    const __m128i pairs = _mm_loadu_si128(reinterpret_cast<const __m128i*>(from));
    const Block numbers = _mm256_and_si256(_mm256_set_m128i(_mm_srli_epi16(pairs, 4), pairs), _mm256_set1_epi8(15));
    // Turns 8 to 15 into -8 to -1.
    const Block eight = _mm256_set1_epi8(8);
    return _mm256_sub_epi8(_mm256_xor_si256(numbers, eight), eight);
  }
  // The dot product of two blocks, in eight parts. This instruction wants one side without signs, so they move to
  // the other side. Two products always fit into its 16 bits, because the numbers of an input are never -128.
  static Numbers dot(Block a, Block b) {
    const Block products = _mm256_maddubs_epi16(_mm256_sign_epi8(a, a), _mm256_sign_epi8(b, a));
    return _mm256_cvtepi32_ps(_mm256_madd_epi16(products, _mm256_set1_epi16(1)));
  }
};

}  // namespace

constexpr Instructions avx2 = {"avx2", vectors::dots<Avx2>, vectors::packed_dots<Avx2, false>,
                              vectors::packed_dots<Avx2, true>, vectors::mix<Avx2>, vectors::softmax<Avx2>,
                              vectors::multiply_by_silu<Avx2>};

}  // namespace homefire::cpu
#endif
