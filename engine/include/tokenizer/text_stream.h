#pragma once

#include "tokenizer/tokenizer.h"

#include <string>
#include <vector>

namespace homefire {

// Turns an answer into text while it is still being written. The text is always valid UTF-8.
class TextStream {
 public:
  // The tokenizer has to outlive this.
  TextStream(const Tokenizer& tokenizer, std::vector<std::string> stop_strings);

  // Adds a token and returns the text that is certain by now. Two things are held back until they are: a
  // character that isn't complete yet, and text that could turn out to be the start of a stop string.
  std::string add(TokenId token);

  // Call this when no more tokens will come. Returns the text that was held back. A character that never
  // became complete is left out.
  std::string finish();

  // Whether a stop string has come up. The text ends right before it.
  bool stopped() const { return stopped_; }

 private:
  const Tokenizer& tokenizer_;
  std::vector<std::string> stop_strings_;
  std::string bytes_;  // the start of a character
  std::string held_;   // maybe the start of a stop string
  bool stopped_ = false;
};

}  // namespace homefire
