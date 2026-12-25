#include "sampling/sampler.h"

#include "core/error.h"

#include <algorithm>
#include <cmath>

namespace homefire {

std::vector<Candidate> candidates(std::span<const float> scores, const SamplingOptions& options) {
  // On a tie the lower token number comes first, so that the order is always the same.
  const auto less_likely = [&](TokenId a, TokenId b) {
    const float score_a = scores[static_cast<std::size_t>(a)];
    const float score_b = scores[static_cast<std::size_t>(b)];
    return score_a < score_b || (score_a == score_b && a > b);
  };
  std::vector<TokenId> tokens(scores.size());
  for (std::size_t i = 0; i < tokens.size(); ++i) tokens[i] = static_cast<TokenId>(i);
  if (options.top_k > 0 && options.top_k < std::ssize(tokens)) {
    const auto limit = tokens.begin() + options.top_k;
    std::ranges::nth_element(tokens, limit, [&](TokenId a, TokenId b) { return less_likely(b, a); });
    tokens.erase(limit, tokens.end());
  }

  // Only differences between scores matter. Making the highest one 0 keeps e^x from overflowing.
  const float highest = std::ranges::max(scores);
  const auto weight = [&](TokenId token) {
    return std::exp((double{scores[static_cast<std::size_t>(token)]} - double{highest}) / options.temperature);
  };
  double total = 0;
  for (const TokenId token : tokens) total += weight(token);

  // A heap hands out the likeliest token first, then the next one. That is much quicker than sorting all
  // of them, because usually only a few are needed.
  std::ranges::make_heap(tokens, less_likely);
  std::vector<Candidate> result;
  double reached = 0;
  while (!tokens.empty() && (result.empty() || reached < options.top_p * total)) {
    std::ranges::pop_heap(tokens, less_likely);
    result.push_back({tokens.back(), weight(tokens.back())});
    reached += result.back().probability;
    tokens.pop_back();
  }
  for (Candidate& candidate : result) candidate.probability /= reached;
  return result;
}

Sampler::Sampler(const SamplingOptions& options) : options_(options), random_(options.seed) {
  // Written so that "not a number" is refused too.
  if (!(options.temperature >= 0 && options.temperature <= 2)) throw Error("The temperature must be between 0 and 2.");
  if (!(options.top_p >= 0 && options.top_p <= 1)) throw Error("Top-p must be between 0 and 1.");
  if (options.top_k < 0) throw Error("Top-k can't be negative. 0 turns it off.");
}

TokenId Sampler::pick(std::span<const float> scores) {
  if (!std::ranges::all_of(scores, [](float score) { return std::isfinite(score); })) {
    throw Error("The model's calculation went wrong. Its files may be damaged, so try downloading it again.");
  }
  if (options_.temperature == 0) return static_cast<TokenId>(std::ranges::max_element(scores) - scores.begin());

  const auto choices = candidates(scores, options_);
  // An even choice between 0 and 1, made from 53 random bits. The standard library has a function for this,
  // but it may give other numbers on another system.
  double left = static_cast<double>(random_() >> 11) * 0x1p-53;
  for (const Candidate& choice : choices) {
    left -= choice.probability;
    if (left < 0) return choice.token;
  }
  return choices.back().token;  // rounding can leave a tiny bit over
}

}  // namespace homefire
