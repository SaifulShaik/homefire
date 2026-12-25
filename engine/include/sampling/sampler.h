#pragma once

#include "tokenizer/tokenizer.h"

#include <cstdint>
#include <random>
#include <span>
#include <vector>

namespace homefire {

struct SamplingOptions {
  // How adventurous the answer is. 0 always takes the likeliest token, and higher values give unlikely
  // ones a better chance. This default and the one for top_p are what the model's makers recommend.
  double temperature = 0.2;
  std::int64_t top_k = 0;  // only this many of the likeliest tokens can be picked. 0 means all of them
  double top_p = 0.9;      // only the likeliest tokens that together reach this share can be picked
  std::uint64_t seed = 0;  // the same seed gives the same answer
};

struct Candidate {
  TokenId token;
  double probability;
};

// The tokens that can be picked, likeliest first, each with its chance. The temperature must not be 0.
std::vector<Candidate> candidates(std::span<const float> scores, const SamplingOptions& options);

// Picks the next token.
class Sampler {
 public:
  explicit Sampler(const SamplingOptions& options);  // throws Error if an option is out of range
  TokenId pick(std::span<const float> scores);       // throws Error if a score isn't a number

 private:
  SamplingOptions options_;
  std::mt19937_64 random_;  // gives the same numbers on every system
};

}  // namespace homefire
