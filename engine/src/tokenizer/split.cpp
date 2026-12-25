#include "tokenizer/split.h"

#include "character_ranges.h"
#include "core/utf8.h"

#include <algorithm>

namespace homefire {
namespace {

enum class Kind { letter, digit, space, other, end };

bool contains(std::span<const CharacterRange> ranges, char32_t code) {
  const auto range = std::ranges::lower_bound(ranges, code, {}, &CharacterRange::last);
  return range != ranges.end() && range->first <= code;
}

struct Character {
  Kind kind;
  std::size_t size;
};

Character character_at(std::string_view text, std::size_t position) {
  if (position == text.size()) return {Kind::end, 0};
  const auto [code, size] = read_character(text.substr(position));
  if (contains(letter_ranges, code)) return {Kind::letter, size};
  if (contains(digit_ranges, code)) return {Kind::digit, size};
  if (contains(space_ranges, code)) return {Kind::space, size};
  return {Kind::other, size};
}

// The length of an English ending like 's or 'll at the start of the text, or 0.
std::size_t length_of_ending(std::string_view text) {
  for (const std::string_view ending : {"'s", "'t", "'re", "'ve", "'m", "'ll", "'d"}) {
    if (text.starts_with(ending)) return ending.size();
  }
  return 0;
}

std::size_t length_of_piece(std::string_view text) {
  const Character first = character_at(text, 0);
  if (first.kind == Kind::digit) return first.size;
  if (const std::size_t length = length_of_ending(text)) return length;

  // A run of letters or of symbols, together with one space in front of it.
  const std::size_t space = text[0] == ' ' ? 1 : 0;
  const Kind kind = character_at(text, space).kind;
  if (kind == Kind::letter || kind == Kind::other) {
    std::size_t length = space;
    for (Character next = character_at(text, length); next.kind == kind; next = character_at(text, length)) {
      length += next.size;
    }
    return length;
  }

  // A run of spaces. If a word or symbol follows, the last space is left for that.
  std::size_t length = 0;
  std::size_t length_before_last = 0;
  Character next = first;
  for (; next.kind == Kind::space; next = character_at(text, length)) {
    length_before_last = length;
    length += next.size;
  }
  const bool nothing_follows = next.kind == Kind::end || next.kind == Kind::digit;
  return nothing_follows || length_before_last == 0 ? length : length_before_last;
}

}  // namespace

std::vector<std::string_view> split_text(std::string_view text) {
  std::vector<std::string_view> pieces;
  while (!text.empty()) {
    pieces.push_back(text.substr(0, length_of_piece(text)));
    text.remove_prefix(pieces.back().size());
  }
  return pieces;
}

}  // namespace homefire
