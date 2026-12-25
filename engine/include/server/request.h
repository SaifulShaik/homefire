#pragma once

#include "core/error.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace homefire {

// A web request that is refused. docs/api.md lists the codes.
class RequestError : public Error {
 public:
  RequestError(int http_status, std::string error_code, const std::string& message)
      : Error(message), status(http_status), code(std::move(error_code)) {}

  int status;
  std::string code;
};

// Something in the request isn't as docs/api.md says.
[[noreturn]] void refuse(const std::string& message);

// These read one field of a request, and refuse it if it is of the wrong kind.
const std::string& read_text(std::string_view name, const nlohmann::json& value, std::size_t longest);
bool read_yes_or_no(std::string_view name, const nlohmann::json& value);
double read_number(std::string_view name, const nlohmann::json& value);
std::uint64_t read_whole_number(std::string_view name, const nlohmann::json& value);

// The body of a request, which has to be a JSON object.
nlohmann::json read_object(std::string_view body);

// Checks a list of messages. Each of them has a role, a content, and whatever else `check_other_field` lets
// through. It gets the role and the field, and refuses what doesn't belong there.
using FieldCheck = void (*)(const std::string& role, const std::string& name, const nlohmann::json& value);
void check_messages(const nlohmann::json& messages, FieldCheck check_other_field);

}  // namespace homefire
