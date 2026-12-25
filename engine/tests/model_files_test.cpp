#include "loader/model_files.h"

#include "core/error.h"
#include "support/models.h"
#include "support/reference.h"

#include <gtest/gtest.h>

namespace homefire::test {
namespace {

class ModelFilesTest : public ModelTest {};

TEST_P(ModelFilesTest, EveryWeightMatchesPython) {
  const SafetensorsFile file(folder() / "model.safetensors");
  const auto expected = read_json(answers() / "manifest.json")["weights"];

  ASSERT_EQ(file.tensors().size(), expected.size());
  for (const auto& [name, weight] : expected.items()) {
    ASSERT_TRUE(file.tensors().contains(name)) << name;
    const TensorView& tensor = file.tensors().at(name);
    EXPECT_EQ(name_of(tensor.type), weight["dtype"].get<std::string>()) << name;
    EXPECT_EQ(tensor.shape, weight["shape"].get<std::vector<std::int64_t>>()) << name;
    const auto values = to_float32(tensor);
    EXPECT_EQ(crc32(std::as_bytes(std::span(values))), weight["crc32"].get<std::uint32_t>()) << name;
  }
}

TEST_P(ModelFilesTest, ConfigAndWeightsFitTogether) {
  const ModelFiles model(folder());
  const auto config = read_json(folder() / "config.json");
  EXPECT_EQ(std::ssize(model.weights.layers), config["num_hidden_layers"].get<std::int64_t>());

  const bool shared = model.weights.output.bytes.data() == model.weights.embeddings.bytes.data();
  EXPECT_EQ(shared, config["tie_word_embeddings"].get<bool>());
}

TEST_P(ModelFilesTest, RefusesWeightsThatDoNotFitTheConfig) {
  const ModelFiles model(folder());
  const auto refuses = [&](auto change) {
    ModelConfig config = model.config;
    change(config);
    EXPECT_THROW(find_weights(config, model.file.tensors()), Error);
  };
  refuses([](ModelConfig& config) { config.num_layers += 1; });
  refuses([](ModelConfig& config) { config.vocab_size += 1; });
  refuses([](ModelConfig& config) { config.intermediate_size *= 2; });
  refuses([](ModelConfig& config) { config.num_key_value_heads = config.num_key_value_heads == 1 ? 2 : 1; });
}

INSTANTIATE_TEST_SUITE_P(Tiny, ModelFilesTest, tiny_models);
INSTANTIATE_TEST_SUITE_P(NeedsDownload, ModelFilesTest, downloaded_models);

}  // namespace
}  // namespace homefire::test
