#include "sched/generation.h"

#include "core/error.h"
#include "model/forward.h"

#include <algorithm>
#include <format>
#include <utility>

namespace homefire {
namespace {

// A long prompt is read in parts of this many tokens, so that it is possible to stop in between.
constexpr std::size_t prompt_part = 32;

}  // namespace

Generation::Generation(const LoadedModel& loaded, std::vector<TokenId> prompt, GenerationOptions options)
    : loaded_(loaded),
      prompt_(std::move(prompt)),
      options_(std::move(options)),
      sampler_(options_.sampling),
      text_(loaded.tokenizer, options_.stop_strings),
      cache_(loaded.model.config) {
  if (prompt_.empty()) throw Error("There is nothing to answer.");
  if (options_.max_tokens == 0) throw Error("The answer needs room for at least one token.");
  const auto longest = static_cast<std::size_t>(loaded.model.config.max_positions);
  if (prompt_.size() >= longest) {
    throw Error(std::format("This is too long for the model. It takes up {} tokens, and there is only room for {}, "
                            "including the answer.", prompt_.size(), longest));
  }
  options_.max_tokens = std::min(options_.max_tokens, longest - prompt_.size());
}

std::string Generation::step() {
  // What the model hasn't seen yet: a part of the prompt, or the token it wrote last.
  std::span<const TokenId> next = answer_;
  if (cache_.length() < prompt_.size()) {
    next = std::span(prompt_).subspan(cache_.length());
    next = next.first(std::min(next.size(), prompt_part));
  } else {
    next = next.last(1);
  }
  const cpu::Matrix rows = forward(loaded_.model, next, cache_);
  if (cache_.length() < prompt_.size()) return "";

  const TokenId token = sampler_.pick(score(loaded_.model, rows.row(rows.rows - 1)));
  if (std::ranges::find(options_.stop_tokens, token) != options_.stop_tokens.end()) {
    finish_reason_ = FinishReason::stop;
    return text_.finish();
  }
  last_token_ = Clock::now();
  if (answer_.empty()) first_token_ = last_token_;
  answer_.push_back(token);
  std::string text = text_.add(token);
  if (text_.stopped()) {
    finish_reason_ = FinishReason::stop;
  } else if (answer_.size() == options_.max_tokens) {
    finish_reason_ = FinishReason::length;
    text += text_.finish();
  }
  return text;
}

GenerationStatistics Generation::statistics() const {
  const auto seconds = [](Clock::duration time) { return std::chrono::duration<double>(time).count(); };
  GenerationStatistics result;
  result.prompt_tokens = prompt_.size();
  result.answer_tokens = answer_.size();
  if (!answer_.empty()) result.seconds_to_first_token = seconds(first_token_ - started_);
  if (answer_.size() > 1) {
    result.tokens_per_second = static_cast<double>(answer_.size() - 1) / seconds(last_token_ - first_token_);
  }
  return result;
}

}  // namespace homefire
