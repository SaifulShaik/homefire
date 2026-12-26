#include "sched/generation.h"

#include "model/forward.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace homefire {

std::size_t longest_text(const ModelConfig& config, const CachePool* pool) {
  const auto longest = static_cast<std::size_t>(config.max_positions);
  return pool && pool->capacity() < longest / cache_block ? pool->capacity() * cache_block : longest;
}

Generation::Generation(const LoadedModel& loaded, std::vector<TokenId> prompt, GenerationOptions options,
                       std::shared_ptr<CachePool> pool, std::uint32_t number)
    : loaded_(loaded),
      text_so_far_(std::move(prompt)),
      prompt_tokens_(text_so_far_.size()),
      options_(std::move(options)),
      sampler_(options_.sampling),
      text_(loaded.tokenizer, options_.stop_strings),
      cache_(pool ? pool : std::make_shared<CachePool>(loaded.model.config), number) {
  if (prompt_tokens_ == 0) throw Error("There is nothing to answer.");
  if (options_.max_tokens == 0) throw Error("The answer needs room for at least one token.");
  const std::size_t longest = longest_text(loaded.model.config, pool.get());
  if (prompt_tokens_ >= longest) {
    throw TooLongError(std::format("This is too long for the model. It takes up {} tokens, and there is only room for {}, "
                            "including the answer.", prompt_tokens_, longest));
  }
  options_.max_tokens = std::min(options_.max_tokens, longest - prompt_tokens_);
  cache_.reuse(text_so_far_);
  reused_tokens_ = cache_.length();
}

std::span<const TokenId> Generation::next(std::size_t most) const {
  const auto unseen = std::span(text_so_far_).subspan(cache_.length());
  return unseen.first(std::min(unseen.size(), most));
}

std::string Generation::step() {
  const cpu::Matrix rows = forward(loaded_.model, next(prompt_part), cache_);
  if (!is_up_to_date()) return "";
  return write(score(loaded_.model, rows.row(rows.rows - 1)));
}

std::string Generation::write(std::span<const float> scores) {
  const TokenId token = sampler_.pick(scores);
  written_.reset();
  if (std::ranges::find(options_.stop_tokens, token) != options_.stop_tokens.end()) {
    finish_reason_ = FinishReason::stop;
    return text_.finish();
  }
  last_token_ = Clock::now();
  if (tokens().empty()) first_token_ = last_token_;
  text_so_far_.push_back(token);
  if (options_.with_chances) {
    std::vector<float> chances(scores.begin(), scores.end());
    cpu::softmax(chances);
    // The logarithm of 0 would be infinite, and JSON has no way to write that.
    const double chance = std::max(chances[static_cast<std::size_t>(token)], 1e-30f);
    written_ = {loaded_.tokenizer.decode(std::span(&token, 1)), std::log(chance)};
  }
  std::string text = text_.add(token);
  if (text_.stopped()) {
    finish_reason_ = FinishReason::stop;
  } else if (tokens().size() == options_.max_tokens) {
    finish_reason_ = FinishReason::length;
    text += text_.finish();
  }
  return text;
}

GenerationStatistics Generation::statistics() const {
  const auto seconds = [](Clock::duration time) { return std::chrono::duration<double>(time).count(); };
  GenerationStatistics result;
  result.prompt_tokens = prompt_tokens_;
  result.reused_tokens = reused_tokens_;
  result.answer_tokens = tokens().size();
  if (!tokens().empty()) result.seconds_to_first_token = seconds(first_token_ - started_);
  if (tokens().size() > 1) {
    result.tokens_per_second = static_cast<double>(tokens().size() - 1) / seconds(last_token_ - first_token_);
  }
  return result;
}

}  // namespace homefire
