#include "core/tensor.h"

#include "core/float16.h"

#include <algorithm>
#include <cstring>

namespace homefire {
namespace {

template <typename Convert>
void convert_all(std::span<const std::byte> bytes, std::span<float> values, Convert convert) {
  for (std::size_t i = 0; i < values.size(); ++i) {
    std::uint16_t bits;  // copied out, because a file doesn't promise that its numbers are aligned
    std::memcpy(&bits, bytes.data() + i * sizeof bits, sizeof bits);
    values[i] = convert(bits);
  }
}

}  // namespace

std::size_t bytes_per_value(DType type) { return type == DType::f32 ? 4 : 2; }

std::string_view name_of(DType type) {
  switch (type) {
    case DType::f32: return "F32";
    case DType::f16: return "F16";
    case DType::bf16: return "BF16";
  }
  return "unknown";
}

std::vector<float> to_float32(const TensorView& tensor) {
  std::vector<float> values(tensor.count());
  switch (tensor.type) {
    case DType::f32:
      std::ranges::copy(tensor.bytes, std::as_writable_bytes(std::span(values)).begin());
      break;
    case DType::f16:
      convert_all(tensor.bytes, values, float16_to_float);
      break;
    case DType::bf16:
      convert_all(tensor.bytes, values, bfloat16_to_float);
      break;
  }
  return values;
}

}  // namespace homefire
