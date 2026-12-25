#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace homefire {

enum class DType { f32, f16, bf16 };

std::size_t bytes_per_value(DType type);
std::string_view name_of(DType type);  // as model files spell it, such as "BF16"

// A tensor's shape, and where its numbers are. The numbers belong to whoever read the file, and stay there.
struct TensorView {
  DType type = DType::f32;
  std::vector<std::int64_t> shape;
  std::span<const std::byte> bytes;

  std::size_t count() const { return bytes.size() / bytes_per_value(type); }
};

// Copies the numbers out as float32, whichever way the file stores them.
std::vector<float> to_float32(const TensorView& tensor);

}  // namespace homefire
