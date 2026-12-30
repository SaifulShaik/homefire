#include "model/forward.h"

#include "core/error.h"
#include "core/workers.h"
#include "cpu/instructions.h"
#include "model/rotary.h"

#include <algorithm>
#include <array>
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
Matrix attention(const ModelConfig& config, const Layer& layer, std::size_t layer_index, std::span<const TextPart> parts,
                 std::span<const Rotation> rotations, const Matrix& input, const StepObserver& observer) {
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
  const auto part_of = [size](auto row, std::size_t head) { return row.subspan(head * size, size); };

  // One piece of work is one head for a few tokens at once, because comparing them together is faster.
  constexpr std::size_t together = 8;
  struct Piece {
    std::size_t part, head, first_token, tokens;
  };
  std::vector<Piece> pieces;
  std::vector<std::size_t> first_rows;  // of each text
  std::vector<Matrix> all_shares;
  std::size_t first_row = 0;
  for (std::size_t p = 0; p < parts.size(); ++p) {
    const std::size_t tokens = parts[p].tokens.size();
    KeyValueCache& cache = *parts[p].cache;
    for (std::size_t token = 0; token < tokens; ++token) {
      const std::size_t row = first_row + token;
      for (std::size_t head = 0; head < heads; ++head) rotations[p].apply(token, part_of(query.row(row), head));
      for (std::size_t head = 0; head < key_value_heads; ++head) rotations[p].apply(token, part_of(key.row(row), head));
      const std::size_t place = cache.length() + token;
      const std::size_t offset = place % cache_block * cache.width();
      std::ranges::copy(key.row(row), cache.keys(layer_index, place / cache_block) + offset);
      std::ranges::copy(value.row(row), cache.values(layer_index, place / cache_block) + offset);
    }
    for (std::size_t head = 0; head < heads; ++head) {
      for (std::size_t i = 0; i < tokens; i += together) pieces.push_back({p, head, i, std::min(together, tokens - i)});
    }
    all_shares.emplace_back(heads * tokens, cache.length() + tokens);
    first_rows.push_back(first_row);
    first_row += tokens;
  }
  show(observer, "query_rotated", query);
  show(observer, "key_rotated", key);

  Matrix mixed(input.rows, heads * size);
  const float scale = 1.0f / std::sqrt(static_cast<float>(size));
  workers().share(pieces.size(), [&](std::size_t first, std::size_t end) {
    for (std::size_t i = first; i < end; ++i) {
      const auto [p, head, first_token, tokens] = pieces[i];
      KeyValueCache& cache = *parts[p].cache;
      Matrix& shares_of_text = all_shares[p];
      // Several neighbouring query heads can share one key/value head.
      const std::size_t shared_head = head * key_value_heads / heads * size;
      const std::size_t first_share = head * parts[p].tokens.size() + first_token;
      const std::size_t row = first_rows[p] + first_token;
      const std::size_t compared = cache.length() + first_token + tokens;
      for (std::size_t done = 0; done < compared; done += cache_block) {
        cpu::instructions().dots({cache.keys(layer_index, done / cache_block) + shared_head,
                                  std::min(cache_block, compared - done), cache.width()},
                                 {part_of(query.row(row), head).data(), tokens, query.columns}, size,
                                 shares_of_text.row(first_share).data() + done, shares_of_text.columns);
      }
      for (std::size_t token = 0; token < tokens; ++token) {
        // A token sees itself and everything before it, but nothing after it.
        const auto all = shares_of_text.row(first_share + token).first(compared);
        const auto shares = all.first(cache.length() + first_token + token + 1);
        std::ranges::fill(all.subspan(shares.size()), 0.0f);
        for (float& share : shares) share *= scale;
        cpu::softmax(shares);
      }
      for (std::size_t done = 0; done < compared; done += cache_block) {
        cpu::instructions().mix({shares_of_text.row(first_share).data() + done, tokens, shares_of_text.columns},
                                {cache.values(layer_index, done / cache_block) + shared_head,
                                 std::min(cache_block, compared - done), cache.width()},
                                size, part_of(mixed.row(row), head).data(), mixed.columns);
      }
    }
  });
  if (observer) show(observer, "attention_weights", all_shares.front());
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
  Matrix hidden(tokens.size(), model.embeddings.columns());
  for (std::size_t i = 0; i < tokens.size(); ++i) {
    if (tokens[i] < 0 || tokens[i] >= model.config.vocab_size) {
      throw Error(std::format("This model has no token number {}.", tokens[i]));
    }
    model.embeddings.copy_row(static_cast<std::size_t>(tokens[i]), hidden.row(i));
  }
  return hidden;
}

namespace {

// Runs one layer on new tokens, given one row for each, and returns their new rows.
Matrix run_layer(const ModelConfig& config, const Layer& layer, std::size_t layer_index, std::span<const TextPart> parts,
                 std::span<const Rotation> rotations, const Matrix& hidden, const StepObserver& observer) {
  const auto epsilon = static_cast<float>(config.rms_norm_eps);
  // Both steps add their result to what was there before, so nothing the earlier layers found gets lost.
  Matrix output = hidden;
  Matrix step = cpu::rms_norm(output, layer.attention_norm, epsilon);
  show(observer, "attention_norm", step);
  step = attention(config, layer, layer_index, parts, rotations, step, observer);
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

}  // namespace

Matrix forward(const Model& model, std::span<const TextPart> parts, const StepObserver& observer) {
  std::vector<TokenId> tokens;
  std::vector<Rotation> rotations;
  for (const TextPart& part : parts) {
    if (!part.cache->make_room(part.tokens.size())) throw Error("There isn't enough memory for such a long text.");
    tokens.insert(tokens.end(), part.tokens.begin(), part.tokens.end());
    rotations.emplace_back(model.config, part.cache->length(), part.tokens.size());
  }
  Matrix hidden = embed(model, tokens);
  if (model.gpu && !observer) {
    hidden = model.gpu->run(hidden, parts, rotations);
    for (const TextPart& part : parts) part.cache->grow(part.tokens.size());
    return hidden;
  }
  show(observer, "embeddings", hidden);
  for (std::size_t i = 0; i < model.layers.size(); ++i) {
    StepObserver layer_observer;
    if (observer) {
      layer_observer = [&](std::string_view step, std::span<const float> values) {
        observer(std::format("layer{}.{}", i, step), values);
      };
    }
    hidden = run_layer(model.config, model.layers[i], i, parts, rotations, hidden, layer_observer);
  }
  hidden = cpu::rms_norm(hidden, model.final_norm, static_cast<float>(model.config.rms_norm_eps));
  show(observer, "final_norm", hidden);
  for (const TextPart& part : parts) part.cache->grow(part.tokens.size());
  return hidden;
}

Matrix forward(const Model& model, std::span<const TokenId> tokens, KeyValueCache& cache, const StepObserver& observer) {
  return forward(model, std::array{TextPart{tokens, &cache}}, observer);
}

Matrix score(const Model& model, const Matrix& rows) {
  return model.gpu ? model.gpu->score(rows) : cpu::multiply(model.output(), rows);
}

std::vector<float> score(const Model& model, std::span<const float> row) {
  Matrix input(1, row.size());
  std::ranges::copy(row, input.values.begin());
  return score(model, input).values;
}

}  // namespace homefire
