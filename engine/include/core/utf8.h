#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace homefire {

struct Utf8Character {
  char32_t code;     // its number in Unicode
  std::size_t size;  // how many bytes it takes
};

// Reads the character at the start of a text, which must not be empty. Bytes that aren't valid UTF-8
// come back one at a time, as U+FFFD.
Utf8Character read_character(std::string_view text);

// The same text, but with U+FFFD in place of every byte that isn't valid UTF-8.
std::string valid_utf8(std::string_view text);

// How many bytes at the end belong to a character whose other bytes haven't arrived yet.
std::size_t unfinished_bytes(std::string_view text);

}  // namespace homefire
