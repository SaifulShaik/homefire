#include "cli/commands.h"
#include "core/error.h"
#include "core/workers.h"
#include "cpu/instructions.h"
#include "loader/catalog.h"
#include "model/forward.h"
#include "sched/generation.h"

#include <CLI/CLI.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

namespace homefire {
namespace {

using Clock = std::chrono::steady_clock;

double seconds_since(Clock::time_point start) { return std::chrono::duration<double>(Clock::now() - start).count(); }

struct Arguments {
  std::string model;
  std::size_t read = 256;
  std::size_t write = 64;
  std::size_t rounds = 5;
  bool json = false;
};

// Which tokens these are makes no difference to the speed, so any will do.
std::vector<TokenId> some_tokens(const Model& model, std::size_t count) {
  std::vector<TokenId> tokens(count);
  for (std::size_t i = 0; i < count; ++i) tokens[i] = static_cast<TokenId>(i) % model.config.vocab_size;
  return tokens;
}

struct Speeds {
  std::vector<double> reading, writing;  // tokens per second in each round
};

// Goes the same way as a real answer. The first token of an answer is counted as part of reading, because
// it comes out of the last step that reads.
Speeds measure_speeds(const LoadedModel& loaded, const Arguments& arguments) {
  Speeds speeds;
  for (std::size_t round = 0; round < arguments.rounds; ++round) {
    Generation answer(loaded, some_tokens(loaded.model, arguments.read),
                      {.sampling = {.temperature = 0}, .max_tokens = arguments.write + 1});
    while (answer.finish_reason() == FinishReason::none) answer.step();
    const GenerationStatistics statistics = answer.statistics();
    speeds.reading.push_back(static_cast<double>(statistics.prompt_tokens) / statistics.seconds_to_first_token);
    speeds.writing.push_back(statistics.tokens_per_second);
  }
  return speeds;
}

enum Part { weights, attention, activation, scoring, rest, part_count };
constexpr std::array<const char*, part_count> part_names = {
    "Multiplying with the weights", "Comparing with earlier tokens", "Activation function", "Scoring every next token",
    "Everything else"};
using Times = std::array<double, part_count>;

// Every step of the model is shown to an observer as soon as it is done. The time since the one before is
// how long it took.
Part part_of(std::string_view step) {
  const std::string_view name = step.substr(step.find('.') + 1);
  if (name == "attention_weights") return attention;
  if (name == "gated") return activation;
  constexpr std::array multiplications = {"query", "key", "value", "attention_out", "gate", "up", "feed_forward_out"};
  return std::ranges::find(multiplications, name) != multiplications.end() ? weights : rest;
}

struct Breakdown {
  Times reading{}, writing{};  // seconds
};

Breakdown measure_parts(const Model& model, const Arguments& arguments) {
  Breakdown breakdown;
  KeyValueCache cache(model.config);
  const auto run = [&](std::span<const TokenId> tokens, Times& times) {
    auto last = Clock::now();
    const auto rows = forward(model, tokens, cache, [&](std::string_view step, std::span<const float>) {
      times[part_of(step)] += seconds_since(last);
      last = Clock::now();
    });
    return rows;
  };
  const std::vector<TokenId> text = some_tokens(model, arguments.read + arguments.write);
  for (std::size_t i = 0; i < arguments.read; i += prompt_part) {
    run(std::span(text).subspan(i, std::min(prompt_part, arguments.read - i)), breakdown.reading);
  }
  for (std::size_t i = arguments.read; i < text.size(); ++i) {
    const auto row = run(std::span(text).subspan(i, 1), breakdown.writing);
    const auto start = Clock::now();
    score(model, row.row(0));
    breakdown.writing[scoring] += seconds_since(start);
  }
  return breakdown;
}

// How many bytes per second the memory delivers when the engine reads it like it reads the model while writing.
double measure_memory() {
  cpu::Matrix numbers(1 << 15, 1 << 11), input(1, 1 << 11);  // 256 MB, far more than fits into any cache
  std::ranges::fill(numbers.values, 1.0f);  // untouched memory could be fetched faster than real numbers
  double fastest = 0;
  for (int round = 0; round < 5; ++round) {
    const auto start = Clock::now();
    cpu::multiply(numbers, input);
    fastest = std::max(fastest, static_cast<double>(numbers.values.size() * sizeof(float)) / seconds_since(start));
  }
  return fastest;
}

// Every token that is written needs all of these numbers once. Embeddings only count if they also do the scoring.
double bytes_per_token(const Model& model) {
  return static_cast<double>(model.size() - (model.own_output ? model.embeddings.size() : 0));
}

double middle(std::vector<double> values) {
  std::ranges::sort(values);
  return values[values.size() / 2];
}

nlohmann::json shares(const Times& times) {
  double total = 0;
  for (const double time : times) total += time;
  nlohmann::json result;
  for (std::size_t part = 0; part < part_count; ++part) result[part_names[part]] = times[part] / total;
  return result;
}

void print(const Speeds& speeds, const Breakdown& breakdown, double memory, double per_token, const std::string& gpu) {
  const auto line = [](const char* what, const std::vector<double>& values) {
    const auto [slowest, fastest] = std::ranges::minmax(values);
    std::cout << std::format("{} {:8.1f} tokens per second   (slowest round {:.1f}, fastest {:.1f})\n", what,
                             middle(values), slowest, fastest);
  };
  const int bits = static_cast<int>(cpu::usual_precision());
  std::cout << (gpu.empty() ? std::format("With {} threads, {} instructions, {} bits\n\n", workers().count(), cpu::instructions().name, bits)
                            : std::format("On the graphics chip ({}), {} bits\n\n", gpu, bits));
  line("Reading", speeds.reading);
  line("Writing", speeds.writing);
  if (!gpu.empty()) return;  // it does everything in one go, so nobody can see where the time goes
  const auto reading = shares(breakdown.reading), writing = shares(breakdown.writing);
  std::cout << std::format("\n{:<32}{:>8}{:>10}\n", "Where the time goes", "Reading", "Writing");
  for (const char* part : part_names) {
    std::cout << std::format("{:<32}{:>7.1f}%{:>9.1f}%\n", part, 100 * reading.at(part).get<double>(),
                             100 * writing.at(part).get<double>());
  }
  std::cout << std::format("\nWriting can't get past {:.1f} tokens per second here. Each token needs all {:.2f} GB of the model, and the\n"
                           "memory delivers {:.1f} GB per second.\n", memory / per_token, per_token / 1e9, memory / 1e9);
}

int measure(const Arguments& arguments) {
  const LoadedModel loaded(find_model_folder(arguments.model));
  const Model& model = loaded.model;
  if (arguments.read + arguments.write + 1 > static_cast<std::size_t>(model.config.max_positions)) {
    throw Error(std::format("This model can only handle {} tokens at once.", model.config.max_positions));
  }
  const std::string gpu = model.gpu ? gpu::device_name() : "";
  measure_parts(model, {.read = prompt_part, .write = 1});  // so that the first round finds everything in memory
  const Speeds speeds = measure_speeds(loaded, arguments);
  const Breakdown breakdown = measure_parts(model, gpu.empty() ? arguments : Arguments{.read = 1, .write = 1});
  const double memory = gpu.empty() ? measure_memory() : 1;
  const double per_token = bytes_per_token(model);
  if (arguments.json) {
    nlohmann::json result = {{"bits", static_cast<int>(cpu::usual_precision())}, {"read_tokens", arguments.read},
                             {"written_tokens", arguments.write}, {"reading", speeds.reading}, {"writing", speeds.writing}};
    if (gpu.empty()) {
      result.update({{"threads", workers().count()},
                     {"instructions", cpu::instructions().name},
                     {"reading_parts", shares(breakdown.reading)},
                     {"writing_parts", shares(breakdown.writing)},
                     {"memory_bytes_per_second", memory},
                     {"bytes_per_token", per_token}});
    } else {
      result["gpu"] = gpu;
    }
    std::cout << result << '\n';
  } else {
    print(speeds, breakdown, memory, per_token, gpu);
  }
  return 0;
}

}  // namespace

void add_measure_command(CLI::App& app, std::function<int()>& run) {
  const auto arguments = std::make_shared<Arguments>();
  CLI::App* command = app.add_subcommand("measure", "Find out how fast a model runs on this computer, and why");
  const auto at_least_one = CLI::Range(std::size_t{1}, std::size_t{1'000'000});
  command->add_option("--model", arguments->model, "The model's name, or the folder it is in")->required();
  command->add_option("--read", arguments->read, "How many tokens to read")->check(at_least_one)->capture_default_str();
  command->add_option("--write", arguments->write, "How many tokens to write")->check(at_least_one)->capture_default_str();
  command->add_option("--rounds", arguments->rounds, "How often to repeat it. The middle result counts")
      ->check(at_least_one)->capture_default_str();
  add_computing_options(*command);
  command->add_flag("--json", arguments->json, "Print every round, for other programs");
  command->callback([arguments, &run] { run = [arguments] { return measure(*arguments); }; });
}

}  // namespace homefire
