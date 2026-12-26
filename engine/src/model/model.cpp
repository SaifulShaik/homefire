#include "model/model.h"

namespace homefire {
namespace {

cpu::Weights weights_from(const TensorView& tensor, cpu::Precision precision) {
  cpu::Matrix matrix;
  matrix.rows = static_cast<std::size_t>(tensor.shape[0]);
  matrix.columns = static_cast<std::size_t>(tensor.shape[1]);
  matrix.values = to_float32(tensor);
  return cpu::Weights(std::move(matrix), precision);
}

}  // namespace

Model::Model(const ModelFiles& files, cpu::Precision precision)
    : config(files.config),
      embeddings(weights_from(files.weights.embeddings, embeddings_precision(precision))),
      final_norm(to_float32(files.weights.final_norm)) {
  if (!config.tie_word_embeddings) own_output = weights_from(files.weights.output, embeddings_precision(precision));
  for (const LayerWeights& from : files.weights.layers) {
    layers.push_back({
        .attention_norm = to_float32(from.attention_norm),
        .query = weights_from(from.query, precision),
        .key = weights_from(from.key, precision),
        .value = weights_from(from.value, precision),
        .attention_out = weights_from(from.attention_out, precision),
        .feed_forward_norm = to_float32(from.feed_forward_norm),
        .gate = weights_from(from.gate, precision),
        .up = weights_from(from.up, precision),
        .down = weights_from(from.down, precision),
    });
  }
}

std::uint64_t Model::size() const {
  std::uint64_t size = embeddings.size() + (own_output ? own_output->size() : 0);
  for (const Layer& layer : layers) {
    for (const cpu::Weights* part : {&layer.query, &layer.key, &layer.value, &layer.attention_out, &layer.gate, &layer.up, &layer.down}) {
      size += part->size();
    }
  }
  return size;
}

}  // namespace homefire
