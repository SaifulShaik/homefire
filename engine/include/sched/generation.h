#pragma once

#include "core/error.h"
#include "kv/cache.h"
#include "model/loaded_model.h"
#include "sampling/sampler.h"
#include "tokenizer/text_stream.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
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
  bool with_chances = false;              // whether to work out how likely each token was
};

// A token of an answer, and how likely the model thought it was, before any sampling options.
struct WrittenToken {
  std::string bytes;  // can be a part of a character
  double log_chance;  // the natural logarithm of its chance
};

enum class FinishReason {
  none,    // the answer isn't finished yet
  stop,    // the model ended its answer, or something to stop at came up
  length,  // the answer was cut off, because it reached its limit or the longest text the model can handle
};

struct GenerationStatistics {
  std::size_t prompt_tokens = 0;
  std::size_t reused_tokens = 0;  // the part of the prompt that the cache still knew
  std::size_t answer_tokens = 0;
  double seconds_to_first_token = 0;  // most of this is spent reading the prompt
  double tokens_per_second = 0;       // from the first token on. 0 if there are too few to tell
};

// The prompt leaves no room for an answer.
class TooLongError : public Error {
 public:
  using Error::Error;
};

// The longest text, answer included, that both the model and the memory for its cache can handle.
std::size_t longest_text(const ModelConfig& config, const CachePool* pool);

// Writes one answer in small steps. Whoever runs it can show the text right away, and can stop after any
// step. Either `step` does everything, or somebody runs several answers through the model together: they pass
// `next` and `cache` to `forward`, and then give the scores for the last token to `write`.
class Generation {
 public:
  // The model has to outlive this. Without a pool, the answer gets one of its own. Throws TooLongError if the prompt is too long for the model, and Error
  // if an option makes no sense.
  Generation(const LoadedModel& loaded, std::vector<TokenId> prompt, GenerationOptions options,
             std::shared_ptr<CachePool> pool = nullptr, std::uint32_t number = 0);
  ~Generation() { pause(); }
  Generation(const Generation&) = delete;
  Generation& operator=(const Generation&) = delete;

  // Reads the next part of the prompt, or writes the next token. Returns the text this adds to the answer,
  // which can be empty. Must not be called once the answer is finished.
  std::string step();

  // The first tokens that the model hasn't seen yet, at most this many. While writing, that is the latest one.
  std::span<const TokenId> next(std::size_t most) const;
  KeyValueCache& cache() { return cache_; }
  // Whether the model has seen everything, so that the next token can be picked.
  bool is_up_to_date() const { return cache_.length() == text_so_far_.size(); }
  bool is_writing() const { return cache_.length() + 1 == text_so_far_.size() && !tokens().empty(); }

  // Picks the next token and returns the text it adds.
  std::string write(std::span<const float> scores);

  // Gives the cache's memory back. The next steps read everything again that isn't there any more, and the
  // answer continues as if nothing had happened.
  void pause() { cache_.clear(text_so_far_); }
  void resume() { cache_.reuse(text_so_far_); }

  // The latest token, if the options ask for chances.
  const std::optional<WrittenToken>& written() const { return written_; }

  FinishReason finish_reason() const { return finish_reason_; }
  std::span<const TokenId> tokens() const { return std::span(text_so_far_).subspan(prompt_tokens_); }
  // How many tokens the cache has to hold before the next one can be picked.
  std::size_t tokens_so_far() const { return text_so_far_.size(); }
  GenerationStatistics statistics() const;

 private:
  using Clock = std::chrono::steady_clock;

  const LoadedModel& loaded_;
  std::vector<TokenId> text_so_far_;  // the prompt, and then the answer
  std::size_t prompt_tokens_;
  std::size_t reused_tokens_ = 0;
  GenerationOptions options_;
  Sampler sampler_;
  TextStream text_;
  KeyValueCache cache_;
  std::optional<WrittenToken> written_;
  FinishReason finish_reason_ = FinishReason::none;
  Clock::time_point started_ = Clock::now();
  Clock::time_point first_token_;
  Clock::time_point last_token_;
};

}  // namespace homefire
