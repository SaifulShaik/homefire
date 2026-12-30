#include "gpu/runner.h"

#include "gpu/gpu.h"
#include "model/forward.h"
#include "model/model.h"
#include "model/rotary.h"

#include <algorithm>
#include <vector>

namespace homefire::gpu {
namespace {

Matrix row_of(std::span<const float> numbers) {
  cpu::Matrix row(1, numbers.size());
  std::ranges::copy(numbers, row.values.begin());
  return Matrix(row);
}

struct LayerWeights {
  explicit LayerWeights(const Layer& layer)
      : attention_norm(row_of(layer.attention_norm)), feed_forward_norm(row_of(layer.feed_forward_norm)),
        query(layer.query), key(layer.key), value(layer.value), attention_out(layer.attention_out),
        gate(layer.gate), up(layer.up), down(layer.down) {}

  Matrix attention_norm, feed_forward_norm;
  Weights query, key, value, attention_out, gate, up, down;
};

class ModelRunner : public Runner {
 public:
  explicit ModelRunner(const Model& model)
      : config_(model.config), layers_(model.layers.begin(), model.layers.end()), final_norm_(row_of(model.final_norm)),
        output_(model.output()) {}

  // The steps are explained in model/forward.cpp. Here they only get lined up, and then the chip does all at once.
  cpu::Matrix run(const cpu::Matrix& embeddings, std::span<const TextPart> parts, std::span<const Rotation> rotations) override {
    const std::size_t rows = embeddings.rows;
    if (!tables_ || tables_->hidden.rows() < rows) tables_ = std::make_unique<Tables>(config_, *this, std::max<std::size_t>(rows, 40));
    const auto [hidden, normed, query, key, value, mixed, gate, up, step] = tables_->first(rows);
    for (std::size_t i = 0; i < rows; ++i) std::ranges::copy(embeddings.row(i), hidden.row(i).begin());

    cpu::Matrix cosines, sines;
    for (const Rotation& rotation : rotations) {
      cosines.append(rotation.cosines);
      sines.append(rotation.sines);
    }
    const Matrix cosine_table(cosines), sine_table(sines);
    const Places places(parts);
    const auto epsilon = static_cast<float>(config_.rms_norm_eps);
    const HeadCounts heads{static_cast<std::uint32_t>(config_.num_heads), static_cast<std::uint32_t>(config_.num_key_value_heads),
                           static_cast<std::uint32_t>(config_.head_size())};
    Work work;
    for (std::size_t i = 0; i < layers_.size(); ++i) {
      const LayerWeights& layer = layers_[i];
      work.rms_norm(hidden, layer.attention_norm, epsilon, normed);
      work.multiply(layer.query, normed, query);
      work.multiply(layer.key, normed, key);
      work.multiply(layer.value, normed, value);
      work.rotate(query, cosine_table, sine_table);
      work.rotate(key, cosine_table, sine_table);
      work.remember(key, value, places, i);
      work.attend(query, places, i, heads, mixed);
      work.multiply(layer.attention_out, mixed, step);
      work.add(hidden, step);

      work.rms_norm(hidden, layer.feed_forward_norm, epsilon, normed);
      work.multiply(layer.gate, normed, gate);
      work.multiply(layer.up, normed, up);
      work.multiply_by_silu(up, gate);
      work.multiply(layer.down, up, step);
      work.add(hidden, step);
    }
    work.rms_norm(hidden, final_norm_, epsilon, normed);
    work.run();
    return normed.copy();
  }

  cpu::Matrix score(const cpu::Matrix& rows) override {
    if (!scores_ || scores_->rows() < rows.rows) scores_ = std::make_unique<Matrix>(rows.rows, output_.rows());
    const Matrix scores = scores_->first(rows.rows), inputs(rows);
    Work work;
    work.multiply(output_, inputs, scores);
    work.run();
    return scores.copy();
  }

 private:
  // What passes from one step to the next. It is kept, because asking for memory every time would be slower.
  struct Tables {
    Tables(const ModelConfig& config, const ModelRunner& runner, std::size_t rows)
        : hidden(rows, static_cast<std::size_t>(config.hidden_size)), normed(rows, hidden.columns()),
          query(rows, runner.layers_[0].query.rows()), key(rows, runner.layers_[0].key.rows()), value(rows, key.columns()),
          mixed(rows, query.columns()), gate(rows, runner.layers_[0].gate.rows()), up(rows, gate.columns()), step(rows, hidden.columns()) {}
    Tables first(std::size_t rows) const {
      Tables part = *this;
      for (Matrix* table : {&part.hidden, &part.normed, &part.query, &part.key, &part.value, &part.mixed, &part.gate, &part.up, &part.step}) {
        *table = table->first(rows);
      }
      return part;
    }
    Matrix hidden, normed, query, key, value, mixed, gate, up, step;
  };

  ModelConfig config_;
  std::vector<LayerWeights> layers_;
  Matrix final_norm_;
  Weights output_;
  std::unique_ptr<Tables> tables_;
  std::unique_ptr<Matrix> scores_;
};

}  // namespace

std::shared_ptr<Runner> make_runner(const Model& model) { return std::make_shared<ModelRunner>(model); }

}  // namespace homefire::gpu
