#pragma once

#include <bit>
#include <cstdint>

namespace homefire {

// bfloat16 is the first half of a float32: same sign and exponent, shorter fraction.
inline float bfloat16_to_float(std::uint16_t bits) { return std::bit_cast<float>(std::uint32_t{bits} << 16); }

// float16 has 1 sign bit, 5 exponent bits and 10 fraction bits. float32 has 1, 8 and 23.
inline float float16_to_float(std::uint16_t bits) {
  const std::uint32_t sign = std::uint32_t{bits & 0x8000u} << 16;
  const std::uint32_t exponent = (bits >> 10) & 0x1Fu;
  const std::uint32_t fraction = bits & 0x3FFu;
  if (exponent == 0) {
    // Zero, and numbers too small for the usual form, which count in steps of 2^-24.
    const float size = static_cast<float>(fraction) * 0x1p-24f;
    return sign ? -size : size;
  }
  // The largest exponent means infinity or NaN in both formats. The others only move to a new zero point.
  const std::uint32_t wide_exponent = exponent == 0x1F ? 0xFF : exponent - 15 + 127;
  return std::bit_cast<float>(sign | (wide_exponent << 23) | (fraction << 13));
}

}  // namespace homefire
