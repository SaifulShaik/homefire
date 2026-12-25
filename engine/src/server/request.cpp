#include "server/request.h"

#include <format>

namespace homefire {
namespace {

using nlohmann::json;

constexpr std::size_t most_messages = 1000;
constexpr std::size_t longest_message = 100'000;

}  // namespace

void refuse(const std::string& message) { throw RequestError(400, "invalid_request", message); }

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

json read_object(std::string_view body) {
  json object = json::parse(body, nullptr, false);
  if (!object.is_object()) refuse("The request has to be a JSON object.");
  return object;
}

void check_messages(const json& messages, FieldCheck check_other_field) {
  if (!messages.is_array()) refuse("\"messages\" has to be a list.");
  if (messages.size() > most_messages) refuse(std::format("There are too many messages. At most {} are allowed.", most_messages));
  for (const json& message : messages) {
    if (!message.is_object() || !message.contains("role") || !message.contains("content")) {
      refuse("Every message needs a \"role\" and a \"content\".");
    }
    const std::string& role = read_text("role", message["role"], 100);
    if (role != "system" && role != "user" && role != "assistant") {
      refuse("The \"role\" of a message has to be \"system\", \"user\" or \"assistant\".");
    }
    read_text("content", message["content"], longest_message);
    for (const auto& [name, value] : message.items()) {
      if (name != "role" && name != "content") check_other_field(role, name, value);
    }
  }
}

}  // namespace homefire
