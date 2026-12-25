#pragma once

#include "core/tensor.h"
#include "loader/mapped_file.h"

#include <filesystem>
#include <map>
#include <span>
#include <string>

namespace homefire {

// Finds the tensors in the bytes of a safetensors file: an 8-byte little-endian header length, a JSON
// header that says where each tensor is, then the numbers. The header is never trusted. Every size and
// position is checked against the real length first, so a damaged file throws Error and can't cause a crash.
std::map<std::string, TensorView> parse_safetensors(std::span<const std::byte> file);

// A safetensors file on disk. Its tensors point into the file, so they are valid only as long as it is.
class SafetensorsFile {
 public:
  explicit SafetensorsFile(const std::filesystem::path& path);

  const std::map<std::string, TensorView>& tensors() const { return tensors_; }

 private:
  MappedFile file_;
  std::map<std::string, TensorView> tensors_;
};

}  // namespace homefire
