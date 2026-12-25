#include "model/forward.h"

#include "core/error.h"
#include "core/workers.h"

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
  workers().share(all_shares.rows, [&](std::size_t first, std::size_t end) {
    for (std::size_t i = first; i < end; ++i) {
      const std::size_t head = i / input.rows;
      const std::size_t token = i % input.rows;
      // Several neighbouring query heads can share one key/value head.
      const std::size_t shared_head = head * key_value_heads / heads;
      // A token sees itself and everything before it, but nothing after it.
      const auto shares = all_shares.row(i).first(earlier + token + 1);
      for (std::size_t other = 0; other < shares.size(); ++other) {
        shares[other] = cpu::dot(part(query.row(token), head), part(cache.keys.row(other), shared_head)) * scale;
      }
      cpu::softmax(shares);
      const auto result = part(mixed.row(token), head);
      for (std::size_t other = 0; other < shares.size(); ++other) {
        const auto taken = part(cache.values.row(other), shared_head);
        for (std::size_t number = 0; number < size; ++number) result[number] += shares[other] * taken[number];
      }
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
    for (std::size_t i = first; i < end; ++i) gated.values[i] *= cpu::silu(gate.values[i]);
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
