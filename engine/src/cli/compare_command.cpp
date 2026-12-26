#include "cli/commands.h"
#include "core/error.h"
#include "core/files.h"
#include "core/memory.h"
#include "loader/catalog.h"
#include "model/forward.h"
#include "model/loaded_model.h"

#include <CLI/CLI.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace homefire {
namespace {

struct Arguments {
  std::string model;
  std::string text;
  std::size_t tokens = 2048;
  bool json = false;
};

constexpr std::size_t window = 256;  // how many tokens the model sees at once

struct Reading {
  int bits;
  double gigabytes;
  std::vector<TokenId> likeliest;  // after each token of the text
  double chance;  // what the model gave the token that really came next, on average (geometric mean)
};

Reading read(const LoadedModel& loaded, int bits, std::uint64_t memory, std::span<const TokenId> text) {
  Reading reading{bits, static_cast<double>(memory) / 1e9, {}, 0};
  double sum = 0;
  for (std::size_t start = 0; start + 1 < text.size(); start += window) {
    KeyValueCache cache(loaded.model.config);
    const std::size_t end = std::min(start + window, text.size() - 1);
    const cpu::Matrix rows = forward(loaded.model, text.subspan(start, end - start), cache);
    for (std::size_t i = 0; i < rows.rows; ++i) {
      std::vector<float> scores = score(loaded.model, rows.row(i));
      reading.likeliest.push_back(static_cast<TokenId>(std::ranges::max_element(scores) - scores.begin()));
      cpu::softmax(scores);
      sum += std::log(std::max(scores[static_cast<std::size_t>(text[start + i + 1])], 1e-30f));
    }
  }
  reading.chance = std::exp(sum / static_cast<double>(reading.likeliest.size()));
  return reading;
}

int compare(const Arguments& arguments) {
  const auto folder = find_model_folder(arguments.model);
  std::vector<Reading> readings;
  // One after the other, because all of them together may not fit into the memory.
  for (const int bits : {32, 8, 4}) {
    const auto precision = static_cast<cpu::Precision>(bits);
    const std::uint64_t memory = ModelFiles(folder).memory(precision);
    if (!fits_in_memory(memory)) {
      std::cerr << std::format("{} bits don't fit into this computer's memory.\n", bits);
      continue;
    }
    const LoadedModel loaded(folder, precision);
    std::vector<TokenId> text = loaded.tokenizer.encode(read_file(arguments.text));
    if (text.size() < 2) throw Error("The text is too short.");
    text.resize(std::min(text.size(), arguments.tokens + 1));
    readings.push_back(read(loaded, bits, memory, text));
  }
  if (readings.empty()) throw Error("This model is too large for this computer.");

  const Reading& first = readings.front();
  nlohmann::json result = nlohmann::json::array();
  for (const Reading& reading : readings) {
    std::size_t same = 0;
    for (std::size_t i = 0; i < first.likeliest.size(); ++i) same += reading.likeliest[i] == first.likeliest[i];
    const double share = static_cast<double>(same) / static_cast<double>(first.likeliest.size());
    result.push_back({{"bits", reading.bits}, {"gigabytes", reading.gigabytes}, {"tokens", first.likeliest.size()},
                      {"compared_with", first.bits}, {"same_likeliest_token", share}, {"chance", reading.chance}});
    if (!arguments.json) {
      std::cout << std::format("{:>2} bits: {:.2f} GB, same likeliest token as with {} bits: {:.1f}% of {}, "
                               "gave the right next token {:.2f}%\n", reading.bits, reading.gigabytes, first.bits,
                               100 * share, first.likeliest.size(), 100 * reading.chance);
    }
  }
  if (arguments.json) std::cout << result << '\n';
  return 0;
}

}  // namespace

void add_compare_command(CLI::App& app, std::function<int()>& run) {
  const auto arguments = std::make_shared<Arguments>();
  CLI::App* command = app.add_subcommand("compare", "Find out how much a model loses with fewer bits");
  command->add_option("--model", arguments->model, "The model's name, or the folder it is in")->required();
  command->add_option("--text", arguments->text, "A text file for the model to read")->required()->check(CLI::ExistingFile);
  command->add_option("--tokens", arguments->tokens, "How many tokens of it to read")
      ->check(CLI::Range(std::size_t{1}, std::size_t{1'000'000}))->capture_default_str();
  command->add_flag("--json", arguments->json, "Print the results for other programs");
  command->callback([arguments, &run] { run = [arguments] { return compare(*arguments); }; });
}

}  // namespace homefire
