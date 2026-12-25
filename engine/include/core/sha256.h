#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>

namespace homefire {

// The SHA-256 checksum, the same one Hugging Face publishes for its files.
class Sha256 {
 public:
  void update(std::span<const std::byte> data);

  // Ends the calculation and returns the checksum as 64 hexadecimal digits.
  std::string finish();

 private:
  void add_block(const std::byte* block);

  std::array<std::uint32_t, 8> state_ = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                         0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::array<std::byte, 64> pending_{};  // data waiting until there is a full block of it
  std::size_t pending_size_ = 0;
  std::uint64_t total_size_ = 0;
};

}  // namespace homefire
