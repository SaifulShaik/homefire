#include "loader/safetensors.h"

#include "core/error.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <format>
#include <nlohmann/json.hpp>
#include <utility>
#include <vector>

namespace homefire {
namespace {

using nlohmann::json;

DType read_type(const std::string& name, const json& entry) {
  const auto found = entry.find("dtype");
  if (found == entry.end() || !found->is_string()) throw Error(std::format("{} has no type", name));
  for (const DType type : {DType::f32, DType::f16, DType::bf16}) {
    if (*found == name_of(type)) return type;
  }
  throw Error(std::format("{} is stored as {}, and only F32, F16 and BF16 can be read", name, found->dump()));
}

// Reads a list of whole numbers. JSON would also allow negative numbers and fractions here.
std::vector<std::uint64_t> read_list(const std::string& name, const json& entry, const char* field) {
  const auto found = entry.find(field);
  if (found == entry.end() || !found->is_array()) throw Error(std::format("{} has no {}", name, field));
  std::vector<std::uint64_t> list;
  for (const json& item : *found) {
    if (!item.is_number_unsigned()) throw Error(std::format("{} has an impossible {}", name, field));
    list.push_back(item.get<std::uint64_t>());
  }
  return list;
}

}  // namespace

std::map<std::string, TensorView> parse_safetensors(std::span<const std::byte> file) {
  static_assert(std::endian::native == std::endian::little, "safetensors files store little-endian numbers");
  std::uint64_t header_size = 0;
  if (file.size() < sizeof header_size) throw Error("it is too short to be a model");
  std::memcpy(&header_size, file.data(), sizeof header_size);
  if (header_size > file.size() - sizeof header_size) throw Error("its header is cut off");

  const char* text = reinterpret_cast<const char*>(file.data()) + sizeof header_size;
  const json header = json::parse(text, text + header_size, nullptr, /*allow_exceptions=*/false);
  if (!header.is_object()) throw Error("its header can't be read");
  const auto numbers = file.subspan(sizeof header_size + header_size);

  std::map<std::string, TensorView> tensors;
  std::vector<std::pair<std::uint64_t, std::uint64_t>> used;  // where each tensor begins and ends
  for (const auto& [name, entry] : header.items()) {
    if (name == "__metadata__") continue;
    const DType type = read_type(name, entry);
    const auto shape = read_list(name, entry, "shape");
    const auto offsets = read_list(name, entry, "data_offsets");

    std::uint64_t size = bytes_per_value(type);
    for (const std::uint64_t length : shape) {
      // Checked before multiplying, so a huge shape can't overflow into a small, believable size.
      if (length != 0 && size > numbers.size() / length) throw Error(std::format("{} is larger than the file", name));
      size *= length;
    }
    if (offsets.size() != 2 || offsets[0] > offsets[1] || offsets[1] > numbers.size()) {
      throw Error(std::format("{} lies outside the file", name));
    }
    if (offsets[1] - offsets[0] != size) throw Error(std::format("the size of {} doesn't match its shape", name));

    used.emplace_back(offsets[0], offsets[1]);
    tensors[name] = {type, {shape.begin(), shape.end()}, numbers.subspan(offsets[0], size)};
  }

  // Together the tensors have to fill the file exactly. A gap or an overlap means some position is wrong.
  std::ranges::sort(used);
  std::uint64_t position = 0;
  for (const auto& [begin, end] : used) {
    if (begin != position) throw Error("its tensors overlap or leave a gap");
    position = end;
  }
  if (position != numbers.size()) throw Error("it has numbers that belong to no tensor");
  return tensors;
}

SafetensorsFile::SafetensorsFile(const std::filesystem::path& path) : file_(path) {
  try {
    tensors_ = parse_safetensors(file_.bytes());
  } catch (const Error& problem) {
    throw Error(std::format("{} is damaged or can't be used: {}. Try downloading the model again.", path.string(),
                            problem.what()));
  }
}

}  // namespace homefire
