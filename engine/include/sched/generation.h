#pragma once

#include "core/error.h"
#include "kv/cache.h"
#include "model/loaded_model.h"
#include "sampling/sampler.h"
#include "tokenizer/text_stream.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace homefire {

// A long prompt is read in parts of this many tokens, so that it is possible to stop in between.
constexpr std::size_t prompt_part = 32;

struct GenerationOptions {
  SamplingOptions sampling;
  std::size_t max_tokens = 512;           // the answer is cut off after this many
  std::vector<TokenId> stop_tokens;       // the answer ends right before any of these
  std::vector<std::string> stop_strings;  // and before any of these
};

enum class FinishReason {
  none,    // the answer isn't finished yet
  stop,    // the model ended its answer, or something to stop at came up
  length,  // the answer was cut off, because it reached its limit or the longest text the model can handle
};

struct GenerationStatistics {
  std::size_t prompt_tokens = 0;
  std::size_t answer_tokens = 0;
  double seconds_to_first_token = 0;  // most of this is spent reading the prompt
  double tokens_per_second = 0;       // from the first token on. 0 if there are too few to tell
};

// The prompt leaves no room for an answer.
class TooLongError : public Error {
 public:
  using Error::Error;
};

// Writes one answer in small steps. Whoever runs it can show the text right away, and can stop after any
// step.
class Generation {
 public:
  // The model has to outlive this. Throws TooLongError if the prompt is too long for the model, and Error
  // if an option makes no sense.
  Generation(const LoadedModel& loaded, std::vector<TokenId> prompt, GenerationOptions options);

  // Reads the next part of the prompt, or writes the next token. Returns the text this adds to the answer,
  // which can be empty. Must not be called once the answer is finished.
  std::string step();

  FinishReason finish_reason() const { return finish_reason_; }
  std::span<const TokenId> tokens() const { return answer_; }
  std::size_t tokens_read() const { return std::min(cache_.length(), prompt_.size()); }  // of the prompt
  GenerationStatistics statistics() const;

 private:
  using Clock = std::chrono::steady_clock;

  const LoadedModel& loaded_;
  std::vector<TokenId> prompt_;
  GenerationOptions options_;
  Sampler sampler_;
  TextStream text_;
  KeyValueCache cache_;
  std::vector<TokenId> answer_;
  FinishReason finish_reason_ = FinishReason::none;
  Clock::time_point started_ = Clock::now();
  Clock::time_point first_token_;
  Clock::time_point last_token_;
};

}  // namespace homefire
