#pragma once

#include "kv/cache.h"
#include "model/model.h"
#include "tokenizer/tokenizer.h"

#include <functional>
#include <span>
#include <string_view>

namespace homefire {

// Is shown the result of every step, so that tests can compare each one.
using StepObserver = std::function<void(std::string_view step, std::span<const float> values)>;

// The model's starting point: one row of numbers for each token. Throws Error if it doesn't know a token.
cpu::Matrix embed(const Model& model, std::span<const TokenId> tokens);

// New tokens that continue the text in a cache, which is empty at the start of a text.
struct TextPart {
  std::span<const TokenId> tokens;
  KeyValueCache* cache;
};

// Runs new tokens of one or more texts through the whole model, all at the same time. Returns one row for each
// token, first those of the first text. `score` turns a row into something readable. The texts don't influence each
// other, and it makes no difference which ones are run together. The observer only understands a single text, and
// makes the processor do the work, because the graphics chip has nothing to show in between.
cpu::Matrix forward(const Model& model, std::span<const TextPart> parts, const StepObserver& observer = nullptr);

// The same for a single text.
cpu::Matrix forward(const Model& model, std::span<const TokenId> tokens, KeyValueCache& cache,
                    const StepObserver& observer = nullptr);

// Gives every token that could come next a score. The highest one belongs to the likeliest token.
// `row` is the result for the last token before it.
std::vector<float> score(const Model& model, std::span<const float> row);

// The same for several rows at once.
cpu::Matrix score(const Model& model, const cpu::Matrix& rows);

}  // namespace homefire
