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

}  // namespace homefire
