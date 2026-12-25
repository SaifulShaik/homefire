#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <nlohmann/json.hpp>
#include <span>
#include <string>
#include <vector>

namespace homefire::test {

struct Array {
  std::vector<std::int64_t> shape;
  std::vector<float> floats;       // filled when the file stores float32
  std::vector<std::int64_t> ints;  // filled when the file stores int64

  std::span<const std::byte> bytes() const {
    return ints.empty() ? std::as_bytes(std::span(floats)) : std::as_bytes(std::span(ints));
  }
};

nlohmann::json read_json(const std::filesystem::path& path);

// Reads one file of answers written by scripts/make_reference.py. It shares no code with the engine's
// model loader on purpose, so a mistake in the loader can't also hide the evidence.
std::map<std::string, Array> read_arrays(const std::filesystem::path& path);

// Gives the same result as Python's zlib.crc32, so both sides can show they hold the same bytes.
std::uint32_t crc32(std::span<const std::byte> bytes);

}  // namespace homefire::test
