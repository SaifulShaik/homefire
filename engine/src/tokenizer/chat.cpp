#include "tokenizer/chat.h"

#include "core/error.h"

#include <nlohmann/json.hpp>

#include <format>
#include <fstream>
#include <string_view>

namespace homefire {
namespace {

constexpr std::string_view default_system_message =
    "You are a helpful AI assistant named SmolLM, trained by Hugging Face";

// The template all three models come with, in the Jinja language. chat_prompt does the same in C++.
constexpr std::string_view known_template =
    "{% for message in messages %}"
    "{% if loop.first and messages[0]['role'] != 'system' %}"
    "{{ '<|im_start|>system\nYou are a helpful AI assistant named SmolLM, trained by Hugging Face<|im_end|>\n' }}"
    "{% endif %}"
    "{{'<|im_start|>' + message['role'] + '\n' + message['content'] + '<|im_end|>' + '\n'}}"
    "{% endfor %}"
    "{% if add_generation_prompt %}{{ '<|im_start|>assistant\n' }}{% endif %}";

}  // namespace

void check_chat_format(const std::filesystem::path& tokenizer_config) {
  std::ifstream in(tokenizer_config, std::ios::binary);
  const auto config = nlohmann::json::parse(in, nullptr, false);
  if (!config.is_object()) throw Error(std::format("{} can't be read.", tokenizer_config.string()));
  const auto found = config.find("chat_template");
  if (found == config.end() || *found != known_template) {
    throw Error("This model can't be used for chatting, because Homefire doesn't know its chat format.");
  }
}

std::vector<TokenId> chat_prompt(const Tokenizer& tokenizer, std::span<const ChatMessage> messages) {
  const TokenId start = tokenizer.special_token("<|im_start|>");
  const TokenId end = tokenizer.special_token("<|im_end|>");
  std::vector<TokenId> prompt;
  const auto add_text = [&](std::string_view text) {
    const auto tokens = tokenizer.encode(text);
    prompt.insert(prompt.end(), tokens.begin(), tokens.end());
  };
  const auto add_message = [&](std::string_view role, std::string_view content) {
    prompt.push_back(start);
    // Encoded together, because one token can cover the line break and the start of the message.
    add_text(std::format("{}\n{}", role, content));
    prompt.push_back(end);
    add_text("\n");
  };
  if (!messages.empty() && messages.front().role != "system") add_message("system", default_system_message);
  for (const ChatMessage& message : messages) add_message(message.role, message.content);
  prompt.push_back(start);
  add_text("assistant\n");
  return prompt;
}

std::vector<TokenId> end_of_answer(const Tokenizer& tokenizer) {
  return {tokenizer.special_token("<|im_end|>"), tokenizer.special_token("<|endoftext|>")};
}

}  // namespace homefire
