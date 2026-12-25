#pragma once

#include "tokenizer/tokenizer.h"

#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace homefire {

struct ChatMessage {
  std::string role;  // system, user or assistant
  std::string content;
};

// Reads a model's tokenizer_config.json and throws Error unless the model was trained on the one chat
// format that chat_prompt writes.
void check_chat_format(const std::filesystem::path& tokenizer_config);

// A conversation in the exact form the model was trained on, ending where its next answer begins. If
// the first message isn't a system message, the model's default one is added.
std::vector<TokenId> chat_prompt(const Tokenizer& tokenizer, std::span<const ChatMessage> messages);

// Takes out the oldest messages until the prompt has at most `most` tokens, and returns how many that were. A
// system message at the start stays. So does the last message, even if it alone is too long. The first message
// that is left is a question, because an answer without its question makes no sense.
std::size_t drop_oldest(const Tokenizer& tokenizer, std::vector<ChatMessage>& messages, std::size_t most);

// The tokens with which a model says that its answer is complete.
std::vector<TokenId> end_of_answer(const Tokenizer& tokenizer);

}  // namespace homefire
