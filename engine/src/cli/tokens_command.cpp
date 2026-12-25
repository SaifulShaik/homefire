#include "cli/commands.h"
#include "core/utf8.h"
#include "loader/catalog.h"
#include "tokenizer/tokenizer.h"

#include <CLI/CLI.hpp>

#include <format>
#include <iostream>
#include <memory>
#include <string>

namespace homefire {
namespace {

// A token in a form that fits on one line. One that holds only a part of a character is shown as bytes.
std::string readable(std::string_view bytes) {
  std::string text;
  std::string numbers;
  for (const char c : bytes) numbers += std::format(" {:02X}", static_cast<unsigned char>(c));
  while (!bytes.empty()) {
    const auto [code, size] = read_character(bytes);
    if (code == 0xFFFD && size == 1) return "part of a character:" + numbers;
    if (code == '\n') {
      text += "\\n";
    } else if (code < 0x20 || code == 0x7F) {
      text += std::format("\\x{:02X}", static_cast<unsigned>(code));
    } else {
      text += bytes.substr(0, size);
    }
    bytes.remove_prefix(size);
  }
  return std::format("\"{}\"", text);
}

int show_tokens(const std::string& model, const std::string& text) {
  const Tokenizer tokenizer(find_model_folder(model) / "tokenizer.json");
  const auto tokens = tokenizer.encode(text);
  for (const TokenId token : tokens) {
    std::cout << std::format("{:>7}  {}\n", token, readable(tokenizer.bytes_of(token)));
  }
  std::cout << std::format("{} tokens\n", tokens.size());
  return 0;
}

}  // namespace

void add_tokens_command(CLI::App& app, std::function<int()>& run) {
  struct Arguments {
    std::string model;
    std::string text;
  };
  const auto arguments = std::make_shared<Arguments>();
  CLI::App* command = app.add_subcommand("tokens", "Show how a model splits a text into tokens");
  command->add_option("--model", arguments->model, "The model's name, or the folder it is in")->required();
  command->add_option("text", arguments->text, "The text to split")->required();
  command->callback([arguments, &run] {
    run = [arguments] { return show_tokens(arguments->model, arguments->text); };
  });
}

}  // namespace homefire
