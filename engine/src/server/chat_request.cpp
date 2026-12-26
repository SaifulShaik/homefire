#include "server/chat_request.h"

#include "server/request.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <map>
#include <random>
#include <utility>

namespace homefire {
namespace {

using nlohmann::json;

constexpr std::size_t most_stop_strings = 4;
constexpr std::size_t longest_stop_string = 1000;

std::vector<ChatMessage> read_messages(const json& value) {
  check_messages(value, [](const std::string&, const std::string& name, const json&) {
    refuse(std::format("A message has no field \"{}\".", name.substr(0, 100)));
  });
  std::vector<ChatMessage> messages;
  for (const json& message : value) messages.push_back({message["role"], message["content"]});
  return messages;
}

std::vector<std::string> read_stop_strings(const json& value) {
  if (value.is_string()) return {read_text("stop", value, longest_stop_string)};
  if (!value.is_array() || value.size() > most_stop_strings) {
    refuse(std::format("\"stop\" has to be a text, or a list of up to {} texts.", most_stop_strings));
  }
  std::vector<std::string> result;
  for (const json& text : value) result.push_back(read_text("stop", text, longest_stop_string));
  return result;
}

// Parts of the OpenAI format that Homefire doesn't have. Asking for exactly what it does anyway is fine.
void check_other_field(const std::string& name, const json& value) {
  static const std::map<std::string, json> only_choice = {
      {"n", 1}, {"presence_penalty", 0}, {"frequency_penalty", 0}, {"top_logprobs", 0}};
  const auto known = only_choice.find(name);
  if (known == only_choice.end()) refuse(std::format("There is no field \"{}\".", name.substr(0, 100)));
  if (value != known->second) refuse(std::format("\"{}\" can only be {}.", name, known->second.dump()));
}

}  // namespace

ChatRequest read_chat_request(const json& request) {
  ChatRequest result;
  SamplingOptions& sampling = result.options.sampling;
  sampling.seed = std::random_device()();
  for (const auto& [name, value] : request.items()) {
    if (value.is_null()) continue;
    if (name == "messages") {
      result.messages = read_messages(value);
    } else if (name == "model") {
      result.model = read_text(name, value, 1000);
    } else if (name == "stream") {
      result.stream = read_yes_or_no(name, value);
    } else if (name == "stream_options") {
      if (!value.is_object() || value.size() != 1 || !value.contains("include_usage")) {
        refuse("\"stream_options\" can only hold \"include_usage\".");
      }
      result.include_usage = read_yes_or_no("include_usage", value["include_usage"]);
    } else if (name == "truncation") {
      const std::string& choice = read_text(name, value, 100);
      if (choice != "auto" && choice != "disabled") refuse("\"truncation\" has to be \"auto\" or \"disabled\".");
      result.drop_oldest_messages = choice == "auto";
    } else if (name == "temperature") {
      sampling.temperature = read_number(name, value);
    } else if (name == "top_p") {
      sampling.top_p = read_number(name, value);
    } else if (name == "top_k") {
      // No model has more than a few hundred thousand tokens, so a larger number means the same.
      sampling.top_k = static_cast<std::int64_t>(std::min<std::uint64_t>(read_whole_number(name, value), 1'000'000));
    } else if (name == "seed") {
      sampling.seed = read_whole_number(name, value);
    } else if (name == "max_tokens" || name == "max_completion_tokens") {
      result.options.max_tokens = read_whole_number(name, value);
    } else if (name == "logprobs") {
      result.options.with_chances = read_yes_or_no(name, value);
    } else if (name == "stop") {
      result.options.stop_strings = read_stop_strings(value);
    } else {
      check_other_field(name, value);
    }
  }
  if (result.messages.empty()) refuse("\"messages\" needs at least one message.");
  return result;
}

}  // namespace homefire
