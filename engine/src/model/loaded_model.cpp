#include "model/loaded_model.h"

#include "core/error.h"
#include "tokenizer/chat.h"

#include <format>

namespace homefire {

LoadedModel::LoadedModel(const std::filesystem::path& folder)
    : tokenizer(folder / "tokenizer.json"), model(ModelFiles(folder)) {
  check_chat_format(folder / "tokenizer_config.json");
  if (tokenizer.size() != model.config.vocab_size) {
    throw Error(std::format("The files in {} don't belong together: the model has {} tokens, but its tokenizer has {}.",
                            folder.string(), model.config.vocab_size, tokenizer.size()));
  }
}

}  // namespace homefire
