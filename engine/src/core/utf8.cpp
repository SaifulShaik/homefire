#include "core/utf8.h"

namespace homefire {

Utf8Character read_character(std::string_view text) {
  constexpr Utf8Character invalid = {0xFFFD, 1};
  const auto first = static_cast<unsigned char>(text[0]);
  if (first < 0x80) return {first, 1};

  // The first byte tells how many follow. Each of those holds six more bits.
  const std::size_t size = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : 2;
  if (first < 0xC0 || first > 0xF7 || text.size() < size) return invalid;
  char32_t code = first & (0x7Fu >> size);
  for (std::size_t i = 1; i < size; ++i) {
    const auto next = static_cast<unsigned char>(text[i]);
    if ((next & 0xC0) != 0x80) return invalid;
    code = code << 6 | (next & 0x3Fu);
  }
  // A character must use the shortest form, and some numbers aren't characters at all.
  constexpr char32_t smallest[] = {0, 0, 0x80, 0x800, 0x10000};
  if (code < smallest[size] || (code >= 0xD800 && code <= 0xDFFF) || code > 0x10FFFF) return invalid;
  return {code, size};
}

std::string valid_utf8(std::string_view text) {
  std::string result;
  while (!text.empty()) {
    const auto [code, size] = read_character(text);
    const bool invalid = code == 0xFFFD && size == 1;
    result += invalid ? "\xEF\xBF\xBD" : text.substr(0, size);
    text.remove_prefix(size);
  }
  return result;
}

std::size_t unfinished_bytes(std::string_view text) {
  for (std::size_t size = 1; size <= 3 && size <= text.size(); ++size) {
    const std::string_view end = text.substr(text.size() - size);
    const auto first = static_cast<unsigned char>(end[0]);
    if ((first & 0xC0) == 0x80) continue;  // the middle of a character, so its first byte is further back
    const std::size_t needed = first >= 0xF0 ? 4 : first >= 0xE0 ? 3 : 2;
    if (first < 0xC2 || first > 0xF4 || size >= needed) return 0;
    if (size == 1) return 1;
    // Fill in the missing bytes. If that gives no valid character, waiting for the real ones is pointless.
    std::string filled(end);
    filled.resize(needed, '\x80');
    return read_character(filled).size == needed ? size : 0;
  }
  return 0;
}

}  // namespace homefire
