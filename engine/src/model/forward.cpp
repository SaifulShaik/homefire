#include "model/forward.h"

#include "core/error.h"
#include "core/workers.h"
#include "cpu/instructions.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace homefire {
namespace {

using cpu::Matrix;

void show(const StepObserver& observer, std::string_view step, const Matrix& result) {
  if (observer) observer(step, result.values);
}

void add(Matrix& sum, const Matrix& other) {
  for (std::size_t i = 0; i < sum.values.size(); ++i) sum.values[i] += other.values[i];
}

// Attention lets every token gather information from the tokens before it. Its query is compared with
// their keys, and the better they fit, the more of their value it takes.
Matrix attention(const ModelConfig& config, const Layer& layer, const Rotation& rotation, const Matrix& input,
                 KeyValueCache::Layer& cache, const StepObserver& observer) {
  Matrix query = cpu::multiply(layer.query, input);
  Matrix key = cpu::multiply(layer.key, input);
  const Matrix value = cpu::multiply(layer.value, input);
  show(observer, "query", query);
  show(observer, "key", key);
  show(observer, "value", value);

  // The work is split between heads, each with its own part of every row.
  const auto size = static_cast<std::size_t>(config.head_size());
  const auto heads = static_cast<std::size_t>(config.num_heads);
  const auto key_value_heads = static_cast<std::size_t>(config.num_key_value_heads);
  const auto part = [size](auto row, std::size_t head) { return row.subspan(head * size, size); };
  for (std::size_t token = 0; token < input.rows; ++token) {
    for (std::size_t head = 0; head < heads; ++head) rotation.apply(token, part(query.row(token), head));
    for (std::size_t head = 0; head < key_value_heads; ++head) rotation.apply(token, part(key.row(token), head));
  }
  show(observer, "query_rotated", query);
  show(observer, "key_rotated", key);

  const std::size_t earlier = cache.keys.rows;
  cache.keys.append(key);
  cache.values.append(value);

  Matrix mixed(input.rows, heads * size);
  Matrix all_shares(heads * input.rows, earlier + input.rows);
  const float scale = 1.0f / std::sqrt(static_cast<float>(size));
  // One piece of work is one head for a few tokens at once, because comparing them together is faster.
  constexpr std::size_t together = 8;
  const std::size_t groups = (input.rows + together - 1) / together;
  workers().share(heads * groups, [&](std::size_t first, std::size_t end) {
    for (std::size_t i = first; i < end; ++i) {
      const std::size_t head = i / groups;
      // Several neighbouring query heads can share one key/value head.
      const std::size_t shared_head = head * key_value_heads / heads;
      const std::size_t first_token = i % groups * together;
      const std::size_t tokens = std::min(together, input.rows - first_token);
      const std::size_t compared = earlier + first_token + tokens;
      cpu::instructions().dots({part(cache.keys.row(0), shared_head).data(), compared, cache.keys.columns},
                               {part(query.row(first_token), head).data(), tokens, query.columns}, size,
                               all_shares.row(head * input.rows + first_token).data(), all_shares.columns);
      for (std::size_t token = first_token; token < first_token + tokens; ++token) {
        // A token sees itself and everything before it, but nothing after it.
        const auto row = all_shares.row(head * input.rows + token).first(compared);
        const auto shares = row.first(earlier + token + 1);
        std::ranges::fill(row.subspan(shares.size()), 0.0f);
        for (float& share : shares) share *= scale;
        cpu::softmax(shares);
      }
      cpu::instructions().mix({all_shares.row(head * input.rows + first_token).data(), tokens, all_shares.columns},
                              {part(cache.values.row(0), shared_head).data(), compared, cache.values.columns}, size,
                              part(mixed.row(first_token), head).data(), mixed.columns);
    }
  });
  show(observer, "attention_weights", all_shares);
  show(observer, "attention_mixed", mixed);
  return cpu::multiply(layer.attention_out, mixed);
}

// The feed-forward step works on each token by itself.
Matrix feed_forward(const Layer& layer, const Matrix& input, const StepObserver& observer) {
  const Matrix gate = cpu::multiply(layer.gate, input);
  Matrix gated = cpu::multiply(layer.up, input);
  show(observer, "gate", gate);
  show(observer, "up", gated);
  workers().share(gated.values.size(), [&](std::size_t first, std::size_t end) {
    cpu::multiply_by_silu(std::span(gated.values).subspan(first, end - first),
                          std::span(gate.values).subspan(first, end - first));
  });
  show(observer, "gated", gated);
  return cpu::multiply(layer.down, gated);
}

}  // namespace

Matrix embed(const Model& model, std::span<const TokenId> tokens) {
  Matrix hidden(tokens.size(), model.embeddings.columns);
  for (std::size_t i = 0; i < tokens.size(); ++i) {
    if (tokens[i] < 0 || tokens[i] >= model.config.vocab_size) {
      throw Error(std::format("This model has no token number {}.", tokens[i]));
    }
    std::ranges::copy(model.embeddings.row(static_cast<std::size_t>(tokens[i])), hidden.row(i).begin());
  }
  return hidden;
}

Matrix run_layer(const ModelConfig& config, const Layer& layer, const Rotation& rotation, const Matrix& hidden,
                 KeyValueCache::Layer& cache, const StepObserver& observer) {
  const auto epsilon = static_cast<float>(config.rms_norm_eps);
  // Both steps add their result to what was there before, so nothing the earlier layers found gets lost.
  Matrix output = hidden;
  Matrix step = cpu::rms_norm(output, layer.attention_norm, epsilon);
  show(observer, "attention_norm", step);
  step = attention(config, layer, rotation, step, cache, observer);
  show(observer, "attention_out", step);
  add(output, step);
  show(observer, "after_attention", output);

  step = cpu::rms_norm(output, layer.feed_forward_norm, epsilon);
  show(observer, "feed_forward_norm", step);
  step = feed_forward(layer, step, observer);
  show(observer, "feed_forward_out", step);
  add(output, step);
  show(observer, "output", output);
  return output;
}

Matrix forward(const Model& model, std::span<const TokenId> tokens, KeyValueCache& cache,
               const StepObserver& observer) {
  Matrix hidden = embed(model, tokens);
  show(observer, "embeddings", hidden);
  const Rotation rotation(model.config, cache.length(), tokens.size());
  for (std::size_t i = 0; i < model.layers.size(); ++i) {
    StepObserver layer_observer;
    if (observer) {
      layer_observer = [&](std::string_view step, std::span<const float> values) {
        observer(std::format("layer{}.{}", i, step), values);
      };
    }
    hidden = run_layer(model.config, model.layers[i], rotation, hidden, cache.layers[i], layer_observer);
  }
  hidden = cpu::rms_norm(hidden, model.final_norm, static_cast<float>(model.config.rms_norm_eps));
  show(observer, "final_norm", hidden);
  return hidden;
}

std::vector<float> score(const Model& model, std::span<const float> row) {
  Matrix input(1, row.size());
  std::ranges::copy(row, input.values.begin());
  return cpu::multiply(model.output(), input).values;
}

}  // namespace homefire
