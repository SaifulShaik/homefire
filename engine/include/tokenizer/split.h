#pragma once

#include <string_view>
#include <vector>

namespace homefire {

// Splits text into the pieces that are turned into tokens one by one. Together they are the whole text.
//
// Every digit is a piece of its own. What lies between digits is split by GPT-2's pattern:
//   's|'t|'re|'ve|'m|'ll|'d| ?\p{L}+| ?\p{N}+| ?[^\s\p{L}\p{N}]+|\s+(?!\S)|\s+
std::vector<std::string_view> split_text(std::string_view text);

}  // namespace homefire
