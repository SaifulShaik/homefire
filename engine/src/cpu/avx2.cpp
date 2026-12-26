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
};

}  // namespace

constexpr Instructions avx2 = {"avx2", vectors::dots<Avx2>, vectors::mix<Avx2>, vectors::softmax<Avx2>,
                              vectors::multiply_by_silu<Avx2>};

}  // namespace homefire::cpu
#endif
