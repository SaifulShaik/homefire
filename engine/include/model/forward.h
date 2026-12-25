#pragma once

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

// Runs one layer on a whole text, given one row for each token, and returns the new rows.
cpu::Matrix run_layer(const ModelConfig& config, const Layer& layer, const Rotation& rotation,
                      const cpu::Matrix& hidden, const StepObserver& observer = nullptr);

// Runs the whole model on a text. Returns a row for each token, with a score for every token that could
// come after it. The highest score belongs to the likeliest one.
cpu::Matrix forward(const Model& model, std::span<const TokenId> tokens, const StepObserver& observer = nullptr);

}  // namespace homefire
