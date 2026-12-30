#pragma once

#include "model/model.h"
#include "tokenizer/tokenizer.h"

#include <filesystem>

namespace homefire {

// A model together with its tokenizer: everything it takes to answer a question.
struct LoadedModel {
  // Throws Error if a file in the model's folder is missing or damaged, if it isn't a chat model that
  // Homefire can run, or if it is too large for this computer.
  explicit LoadedModel(const std::filesystem::path& folder, cpu::Precision precision = cpu::usual_precision(),
                       gpu::Choice where = gpu::usual_choice());

  Tokenizer tokenizer;
  Model model;
};

}  // namespace homefire
