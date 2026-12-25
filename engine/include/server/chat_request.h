#pragma once

#include "sched/generation.h"
#include "tokenizer/chat.h"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

namespace homefire {

struct ChatRequest {
  std::vector<ChatMessage> messages;
  std::string model;  // empty if the request doesn't say
  bool stream = false;
  bool include_usage = false;
  bool drop_oldest_messages = false;  // instead of refusing a conversation that is too long
  GenerationOptions options;
};

// Reads a request to /v1/chat/completions. Throws RequestError if anything in it isn't as docs/api.md says.
// Whether the numbers are in range is checked later, by the engine.
ChatRequest read_chat_request(const nlohmann::json& request);

}  // namespace homefire
