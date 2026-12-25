#pragma once

#include "core/error.h"
#include "sched/generation.h"
#include "tokenizer/chat.h"

#include <string>
#include <string_view>
#include <vector>

namespace homefire {

// A web request that is refused. docs/api.md lists the codes.
class RequestError : public Error {
 public:
  RequestError(int http_status, std::string error_code, const std::string& message)
      : Error(message), status(http_status), code(std::move(error_code)) {}

  int status;
  std::string code;
};

struct ChatRequest {
  std::vector<ChatMessage> messages;
  std::string model;  // empty if the request doesn't say
  bool stream = false;
  bool include_usage = false;
  GenerationOptions options;
};

// Reads the body of a request to /v1/chat/completions. Throws RequestError if anything in it isn't as
// docs/api.md says. Whether the numbers are in range is checked later, by the engine.
ChatRequest parse_chat_request(std::string_view body);

}  // namespace homefire
