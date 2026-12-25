#include "core/float16.h"
#include "core/tensor.h"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

namespace homefire::test {
namespace {

// Works out what a 16-bit number means directly from the definition of its format.
double meaning_of(std::uint32_t bits, int exponent_bits, int fraction_bits) {
  const int largest_exponent = (1 << exponent_bits) - 1;
  const int bias = largest_exponent / 2;
  const double sign = (bits >> 15) ? -1.0 : 1.0;
  const int exponent = static_cast<int>(bits >> fraction_bits) & largest_exponent;
  const int fraction = static_cast<int>(bits) & ((1 << fraction_bits) - 1);
  if (exponent == largest_exponent) {
    return fraction == 0 ? sign * std::numeric_limits<double>::infinity() : std::numeric_limits<double>::quiet_NaN();
  }
  if (exponent == 0) return sign * std::ldexp(fraction, 1 - bias - fraction_bits);
  return sign * std::ldexp((1 << fraction_bits) + fraction, exponent - bias - fraction_bits);
}

bool same_number(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return std::isnan(a) && std::isnan(b);
  return a == b && std::signbit(a) == std::signbit(b);
}

TEST(Tensor, ConvertsEveryPossible16BitNumber) {
  int wrong = 0;
  for (std::uint32_t bits = 0; bits < 65536; ++bits) {
    const auto stored = static_cast<std::uint16_t>(bits);
    wrong += !same_number(float16_to_float(stored), meaning_of(bits, 5, 10));
    wrong += !same_number(bfloat16_to_float(stored), meaning_of(bits, 8, 7));
  }
  EXPECT_EQ(wrong, 0);
}

TEST(Tensor, ReadsNumbersThatAreNotAligned) {
  // 1.0 and -2.0 in each format, starting one byte into the array.
  const std::uint8_t as_f32[] = {0xAA, 0x00, 0x00, 0x80, 0x3F, 0x00, 0x00, 0x00, 0xC0};
  const std::uint8_t as_f16[] = {0xAA, 0x00, 0x3C, 0x00, 0xC0};
  const std::uint8_t as_bf16[] = {0xAA, 0x80, 0x3F, 0x00, 0xC0};
  const std::vector<float> expected = {1.0f, -2.0f};
  EXPECT_EQ(to_float32({DType::f32, {2}, std::as_bytes(std::span(as_f32)).subspan(1)}), expected);
  EXPECT_EQ(to_float32({DType::f16, {2}, std::as_bytes(std::span(as_f16)).subspan(1)}), expected);
  EXPECT_EQ(to_float32({DType::bf16, {2}, std::as_bytes(std::span(as_bf16)).subspan(1)}), expected);
  EXPECT_TRUE(to_float32({DType::f32, {0}, {}}).empty());
}

}  // namespace
}  // namespace homefire::test
