#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace homefire {

using TokenId = std::int32_t;

// Turns text into the numbers a model works with, and back.
class Tokenizer {
 public:
  // Reads a model's tokenizer.json. Throws Error if it is damaged or has rules this code doesn't follow.
  explicit Tokenizer(const std::filesystem::path& file);

  // Text that looks like a special token, such as <|im_end|>, stays ordinary text. That way nothing a
  // person types or pastes can pretend to be a message from someone else.
  std::vector<TokenId> encode(std::string_view text) const;

  // The same, but special tokens are recognised. This is how the Python library treats all text.
  std::vector<TokenId> encode_with_special_tokens(std::string_view text) const;

  // The text of these tokens, without the special ones. A token can hold just a part of a character, so
  // the result isn't always complete UTF-8.
  std::string decode(std::span<const TokenId> tokens) const;

  const std::string& bytes_of(TokenId token) const { return bytes_.at(static_cast<std::size_t>(token)); }
  bool is_special(TokenId token) const;
  TokenId special_token(std::string_view text) const;  // throws Error if there is no such token
  std::int64_t size() const { return std::ssize(bytes_); }

 private:
  struct Merge {
    std::int32_t rank;  // its place in the list of rules. Lower ones come first
    TokenId result;
  };
  struct SpecialToken {
    std::string text;
    TokenId token;
  };

  void add_text(std::string_view text, std::vector<TokenId>& tokens) const;
  void add_piece(std::string_view piece, std::vector<TokenId>& tokens) const;

  std::vector<std::string> bytes_;  // what each token stands for
  std::array<TokenId, 256> token_of_byte_{};
  std::unordered_map<std::uint64_t, Merge> merges_;  // by the pair of tokens they join
  std::vector<SpecialToken> special_tokens_;         // longest first
};

}  // namespace homefire
