#pragma once

#include "kv/cache.h"
#include "model/model.h"
#include "model/rotary.h"
#include "tokenizer/tokenizer.h"

#include <functional>
#include <span>
#include <string_view>

namespace homefire {

// Is shown the result of every step, so that tests can compare each one.
using StepObserver = std::function<void(std::string_view step, std::span<const float> values)>;

// The model's starting point: one row of numbers for each token. Throws Error if it doesn't know a token.
cpu::Matrix embed(const Model& model, std::span<const TokenId> tokens);

// Runs one layer on new tokens, given one row for each, and returns their new rows. Earlier tokens are
// found in the cache, and these are added to it.
cpu::Matrix run_layer(const ModelConfig& config, const Layer& layer, const Rotation& rotation,
                      const cpu::Matrix& hidden, KeyValueCache::Layer& cache, const StepObserver& observer = nullptr);

// Runs new tokens through the whole model. They continue the text in the cache, which is empty at the
// start of a text. Returns one row for each new token. `score` turns it into something readable.
cpu::Matrix forward(const Model& model, std::span<const TokenId> tokens, KeyValueCache& cache,
                    const StepObserver& observer = nullptr);

// Gives every token that could come next a score. The highest one belongs to the likeliest token.
// `row` is the result for the last token before it.
std::vector<float> score(const Model& model, std::span<const float> row);

}  // namespace homefire
