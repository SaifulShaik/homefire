#include "tokenizer/chat.h"

#include "core/error.h"

#include <nlohmann/json.hpp>

#include <cstddef>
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

void add_text(const Tokenizer& tokenizer, std::string_view text, std::vector<TokenId>& tokens) {
  const auto more = tokenizer.encode(text);
  tokens.insert(tokens.end(), more.begin(), more.end());
}

std::vector<TokenId> message_tokens(const Tokenizer& tokenizer, std::string_view role, std::string_view content) {
  std::vector<TokenId> tokens = {tokenizer.special_token("<|im_start|>")};
  // Encoded together, because one token can cover the line break and the start of the message.
  add_text(tokenizer, std::format("{}\n{}", role, content), tokens);
  tokens.push_back(tokenizer.special_token("<|im_end|>"));
  add_text(tokenizer, "\n", tokens);
  return tokens;
}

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
  std::vector<TokenId> prompt;
  const auto add_message = [&](std::string_view role, std::string_view content) {
    const auto tokens = message_tokens(tokenizer, role, content);
    prompt.insert(prompt.end(), tokens.begin(), tokens.end());
  };
  if (!messages.empty() && messages.front().role != "system") add_message("system", default_system_message);
  for (const ChatMessage& message : messages) add_message(message.role, message.content);
  prompt.push_back(tokenizer.special_token("<|im_start|>"));
  add_text(tokenizer, "assistant\n", prompt);
  return prompt;
}

std::size_t drop_oldest(const Tokenizer& tokenizer, std::vector<ChatMessage>& messages, std::size_t most) {
  std::size_t size = chat_prompt(tokenizer, messages).size();
  const std::size_t first = !messages.empty() && messages.front().role == "system" ? 1 : 0;
  std::size_t end = first;  // everything from `first` up to here goes
  const auto leaves_an_answer_alone = [&] { return end > first && messages[end].role != "user"; };
  while (end + 1 < messages.size() && (size > most || leaves_an_answer_alone())) {
    size -= message_tokens(tokenizer, messages[end].role, messages[end].content).size();
    ++end;
  }
  const auto position = [&](std::size_t i) { return messages.begin() + static_cast<std::ptrdiff_t>(i); };
  messages.erase(position(first), position(end));
  return end - first;
}

std::vector<TokenId> end_of_answer(const Tokenizer& tokenizer) {
  return {tokenizer.special_token("<|im_end|>"), tokenizer.special_token("<|endoftext|>")};
}

}  // namespace homefire
