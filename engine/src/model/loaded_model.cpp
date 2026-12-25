#include "model/loaded_model.h"

#include "core/error.h"
#include "core/memory.h"
#include "tokenizer/chat.h"

#include <format>

namespace homefire {

namespace {

// The check comes before the weights are read, because afterwards it would be too late.
Model load_if_it_fits(const std::filesystem::path& folder) {
  const ModelFiles files(folder);
  check_memory(files.memory());
  return Model(files);
}

}  // namespace

LoadedModel::LoadedModel(const std::filesystem::path& folder)
    : tokenizer(folder / "tokenizer.json"), model(load_if_it_fits(folder)) {
  check_chat_format(folder / "tokenizer_config.json");
  if (tokenizer.size() != model.config.vocab_size) {
    throw Error(std::format("The files in {} don't belong together: the model has {} tokens, but its tokenizer has {}.",
                            folder.string(), model.config.vocab_size, tokenizer.size()));
  }
}

}  // namespace homefire
