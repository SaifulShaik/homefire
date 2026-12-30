#include "cli/commands.h"
#include "core/utf8.h"
#include "loader/catalog.h"
#include "sched/generation.h"
#include "tokenizer/chat.h"

#include <CLI/CLI.hpp>

#include <cstdint>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <random>
#include <string>

namespace homefire {
namespace {

struct Arguments {
  std::string model;
  std::string question;
  std::optional<std::string> system;
  std::optional<std::uint32_t> seed;
  GenerationOptions options;
};

// Control characters could change the terminal's colours or title, so only line breaks and tabs get through.
std::string safe_for_terminal(std::string_view text) {
  std::string result;
  while (!text.empty()) {
    const auto [code, size] = read_character(text);
    const bool control = code < 0x20 || (code >= 0x7F && code < 0xA0);
    if (!control || code == '\n' || code == '\t') result += text.substr(0, size);
    text.remove_prefix(size);
  }
  return result;
}

int chat(const Arguments& arguments) {
  const LoadedModel loaded(find_model_folder(arguments.model));
  std::vector<ChatMessage> messages;
  if (arguments.system) messages.push_back({"system", *arguments.system});
  messages.push_back({"user", arguments.question});

  GenerationOptions options = arguments.options;
  options.stop_tokens = end_of_answer(loaded.tokenizer);
  options.sampling.seed = arguments.seed ? *arguments.seed : std::random_device()();
  Generation answer(loaded, chat_prompt(loaded.tokenizer, messages), options);
  while (answer.finish_reason() == FinishReason::none) std::cout << safe_for_terminal(answer.step()) << std::flush;
  std::cout << std::endl;

  // On a separate channel, so that `homefire chat ... > file` saves just the answer.
  const GenerationStatistics statistics = answer.statistics();
  if (answer.finish_reason() == FinishReason::length) {
    std::cerr << (statistics.answer_tokens == options.max_tokens
                      ? "\nThe answer was cut off at its limit. --max-tokens allows a longer one.\n"
                      : "\nThe answer was cut off, because the model can't handle a longer text.\n");
  }
  std::cerr << std::format("\n{} tokens at {:.1f} per second{}, the first one after {:.2f} s. The prompt has {} tokens.",
                           statistics.answer_tokens, statistics.tokens_per_second, loaded.model.gpu ? " on the graphics chip" : "", statistics.seconds_to_first_token,
                           statistics.prompt_tokens);
  if (options.sampling.temperature > 0) std::cerr << std::format(" --seed {} gives this answer again.", options.sampling.seed);
  std::cerr << '\n';
  return 0;
}

}  // namespace

void add_chat_command(CLI::App& app, std::function<int()>& run) {
  const auto arguments = std::make_shared<Arguments>();
  GenerationOptions& options = arguments->options;
  CLI::App* command = app.add_subcommand("chat", "Ask a model a question");
  command->add_option("--model", arguments->model, "The model's name, or the folder it is in")->required();
  command->add_option("question", arguments->question, "The question, in quotes")->required();
  command->add_option("--system", arguments->system, "What kind of assistant to be, instead of the usual instructions");
  command->add_option("--temperature", options.sampling.temperature,
                      "How adventurous the answer is, from 0 (always the likeliest word) to 2")->capture_default_str();
  command->add_option("--top-p", options.sampling.top_p,
                      "Only use the likeliest tokens that together reach this share, from 0 to 1")->capture_default_str();
  command->add_option("--top-k", options.sampling.top_k,
                      "Only use this many of the likeliest tokens. 0 means all of them")->capture_default_str();
  command->add_option("--seed", arguments->seed, "A number. The same one gives the same answer again");
  command->add_option("--max-tokens", options.max_tokens, "Cut the answer off after this many tokens")->capture_default_str();
  command->add_option("--stop", options.stop_strings, "End the answer before this text. Can be used more than once")
      ->allow_extra_args(false);
  add_computing_options(*command);
  command->callback([arguments, &run] { run = [arguments] { return chat(*arguments); }; });
}

}  // namespace homefire
