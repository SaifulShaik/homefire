#pragma once

#include <cstddef>
#include <filesystem>
#include <span>

namespace homefire {

// A file that can be read as if it were memory. The system fetches each part when it is first used,
// so opening a 3 GB model is instant, and parts that sit unused can be dropped again.
class MappedFile {
 public:
  explicit MappedFile(const std::filesystem::path& path);
  ~MappedFile();
  MappedFile(const MappedFile&) = delete;
  MappedFile& operator=(const MappedFile&) = delete;

  std::span<const std::byte> bytes() const { return bytes_; }

 private:
  std::span<const std::byte> bytes_;
};

}  // namespace homefire
