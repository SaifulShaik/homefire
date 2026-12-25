#include "support/reference.h"

#include <array>
#include <bit>
#include <fstream>
#include <stdexcept>

namespace homefire::test {

nlohmann::json read_json(const std::filesystem::path& path) {
  std::ifstream file(path);
  if (!file) throw std::runtime_error("Can't open " + path.string());
  return nlohmann::json::parse(file);
}

std::map<std::string, Array> read_arrays(const std::filesystem::path& path) {
  static_assert(std::endian::native == std::endian::little, "safetensors files store little-endian numbers");
  std::ifstream file(path, std::ios::binary);
  if (!file) throw std::runtime_error("Can't open " + path.string());

  // The file is an 8-byte header length, a JSON header, then the raw numbers.
  std::uint64_t header_length = 0;
  file.read(reinterpret_cast<char*>(&header_length), sizeof header_length);
  if (!file || header_length > std::filesystem::file_size(path)) {
    throw std::runtime_error(path.string() + " isn't a safetensors file");
  }
  std::string header(header_length, '\0');
  file.read(header.data(), static_cast<std::streamsize>(header_length));
  const std::streamoff numbers_start = file.tellg();

  std::map<std::string, Array> arrays;
  const auto entries = nlohmann::json::parse(header);
  for (const auto& [name, entry] : entries.items()) {
    if (name == "__metadata__") continue;
    const std::int64_t begin = entry["data_offsets"][0], end = entry["data_offsets"][1];
    const std::string dtype = entry["dtype"];
    Array& array = arrays[name];
    array.shape = entry["shape"].get<std::vector<std::int64_t>>();

    const auto read_into = [&](auto& values) {
      values.resize(static_cast<std::size_t>(end - begin) / sizeof values[0]);
      file.seekg(numbers_start + begin);
      file.read(reinterpret_cast<char*>(values.data()), end - begin);
    };
    if (dtype == "F32") {
      read_into(array.floats);
    } else if (dtype == "I64") {
      read_into(array.ints);
    } else {
      throw std::runtime_error(name + " has an unexpected type: " + dtype);
    }
    if (!file) throw std::runtime_error(path.string() + " ends too early");
  }
  return arrays;
}

std::uint32_t crc32(std::span<const std::byte> bytes) {
  static const auto table = [] {
    std::array<std::uint32_t, 256> entries{};
    for (std::uint32_t i = 0; i < 256; ++i) {
      std::uint32_t value = i;
      for (int bit = 0; bit < 8; ++bit) value = (value >> 1) ^ ((value & 1) ? 0xEDB88320u : 0u);
      entries[i] = value;
    }
    return entries;
  }();
  std::uint32_t crc = 0xFFFFFFFFu;
  for (const std::byte b : bytes) crc = (crc >> 8) ^ table[(crc ^ std::to_integer<std::uint32_t>(b)) & 0xFFu];
  return ~crc;
}

}  // namespace homefire::test
