#include "server/chat_request.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <format>
#include <map>
#include <random>
#include <utility>

namespace homefire {
namespace {

using nlohmann::json;

constexpr std::size_t most_messages = 1000;
constexpr std::size_t longest_message = 100'000;
constexpr std::size_t most_stop_strings = 4;
constexpr std::size_t longest_stop_string = 1000;

[[noreturn]] void refuse(const std::string& message) { throw RequestError(400, "invalid_request", message); }

const std::string& read_text(std::string_view name, const json& value, std::size_t longest) {
  if (!value.is_string()) refuse(std::format("\"{}\" has to be a text.", name));
  const auto& text = value.get_ref<const std::string&>();
  if (text.size() > longest) refuse(std::format("\"{}\" is too long. At most {} bytes are allowed.", name, longest));
  return text;
}

bool read_yes_or_no(std::string_view name, const json& value) {
  if (!value.is_boolean()) refuse(std::format("\"{}\" has to be true or false.", name));
  return value.get<bool>();
}

double read_number(std::string_view name, const json& value) {
  if (!value.is_number()) refuse(std::format("\"{}\" has to be a number.", name));
  return value.get<double>();
}

std::uint64_t read_whole_number(std::string_view name, const json& value) {
  if (!value.is_number_unsigned()) refuse(std::format("\"{}\" has to be a whole number, and not a negative one.", name));
  return value.get<std::uint64_t>();
}

std::vector<ChatMessage> read_messages(const json& value) {
  if (!value.is_array() || value.empty()) refuse("\"messages\" has to be a list with at least one message.");
  if (value.size() > most_messages) refuse(std::format("There are too many messages. At most {} are allowed.", most_messages));
  std::vector<ChatMessage> messages;
  for (const json& entry : value) {
    if (!entry.is_object() || entry.size() != 2 || !entry.contains("role") || !entry.contains("content")) {
      refuse("Every message needs a \"role\" and a \"content\", and nothing else.");
    }
    const std::string& role = read_text("role", entry["role"], 100);
    if (role != "system" && role != "user" && role != "assistant") {
      refuse("The \"role\" of a message has to be \"system\", \"user\" or \"assistant\".");
    }
    messages.push_back({role, read_text("content", entry["content"], longest_message)});
  }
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
      {"n", 1}, {"presence_penalty", 0}, {"frequency_penalty", 0}, {"logprobs", false}};
  const auto known = only_choice.find(name);
  if (known == only_choice.end()) refuse(std::format("There is no field \"{}\".", name.substr(0, 100)));
  if (value != known->second) refuse(std::format("\"{}\" can only be {}.", name, known->second.dump()));
}

}  // namespace

ChatRequest parse_chat_request(std::string_view body) {
  const json request = json::parse(body, nullptr, false);
  if (!request.is_object()) refuse("The request has to be a JSON object.");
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
    } else if (name == "stop") {
      result.options.stop_strings = read_stop_strings(value);
    } else {
      check_other_field(name, value);
    }
  }
  if (result.messages.empty()) refuse("\"messages\" is missing.");
  return result;
}

}  // namespace homefire
