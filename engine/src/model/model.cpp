#include "model/model.h"

namespace homefire {
namespace {

cpu::Matrix matrix_from(const TensorView& tensor) {
  cpu::Matrix matrix;
  matrix.rows = static_cast<std::size_t>(tensor.shape[0]);
  matrix.columns = static_cast<std::size_t>(tensor.shape[1]);
  matrix.values = to_float32(tensor);
  return matrix;
}

}  // namespace

Model::Model(const ModelFiles& files)
    : config(files.config),
      embeddings(matrix_from(files.weights.embeddings)),
      final_norm(to_float32(files.weights.final_norm)) {
  if (!config.tie_word_embeddings) own_output = matrix_from(files.weights.output);
  for (const LayerWeights& from : files.weights.layers) {
    layers.push_back({
        .attention_norm = to_float32(from.attention_norm),
        .query = matrix_from(from.query),
        .key = matrix_from(from.key),
        .value = matrix_from(from.value),
        .attention_out = matrix_from(from.attention_out),
        .feed_forward_norm = to_float32(from.feed_forward_norm),
        .gate = matrix_from(from.gate),
        .up = matrix_from(from.up),
        .down = matrix_from(from.down),
    });
  }
}

}  // namespace homefire
