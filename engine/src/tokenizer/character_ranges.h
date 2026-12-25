#pragma once

#include <span>

namespace homefire {

struct CharacterRange {
  char32_t first;
  char32_t last;
};

// In order, and without overlaps.
extern const std::span<const CharacterRange> letter_ranges;
extern const std::span<const CharacterRange> digit_ranges;
extern const std::span<const CharacterRange> space_ranges;

}  // namespace homefire
