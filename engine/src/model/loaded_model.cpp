#include "model/loaded_model.h"

#include "core/error.h"
#include "core/memory.h"
#include "tokenizer/chat.h"

#include <format>

namespace homefire {

namespace {

// Why a model can't run on the graphics chip, or nothing if it can.
std::string problem_with_gpu(const ModelFiles& files, cpu::Precision precision) {
  if (!gpu::is_available()) return "This computer has no graphics chip that Homefire can use.";
  if (!gpu::can_run(files.config)) return "The graphics chip can't run this model, because its attention heads have an unusual size.";
  // Only the packed weights can be shared with the processor. Others are there twice.
  const std::uint64_t needed = files.memory(precision) * (precision == cpu::Precision::float32 ? 2 : 1);
  if (needed <= gpu::memory_limit()) return "";
  return std::format("This model is too large for the graphics chip. It takes up {:.1f} GB, and the chip may only use {:.1f} GB. Try "
                     "a smaller model, or the processor.", static_cast<double>(needed) / (1 << 30), static_cast<double>(gpu::memory_limit()) / (1 << 30));
}

// With small models the processor writes faster, because starting the graphics chip for every token takes longer than
// the math. docs/results.md has the numbers: at 0.15 GB it writes half as
// fast. From 1.1 GB on it reads 2.6 times as fast and writes almost as fast. Nothing in between has been measured.
constexpr std::uint64_t large_enough_for_gpu = 1'000'000'000;

// The check comes before the weights are read, because afterwards it would be too late.
Model load_if_it_fits(const std::filesystem::path& folder, cpu::Precision precision, gpu::Choice where) {
  const ModelFiles files(folder);
  if (where == gpu::Choice::graphics) {
    if (const std::string problem = problem_with_gpu(files, precision); !problem.empty()) throw Error(problem);
  }
  const bool twice = where == gpu::Choice::graphics && precision == cpu::Precision::float32;
  check_memory(files.memory(precision) * (twice ? 2 : 1));
  Model model(files, precision);
  if (where == gpu::Choice::graphics) {
    model.gpu = gpu::make_runner(model);
  } else if (where == gpu::Choice::automatic && precision != cpu::Precision::float32 &&
             files.memory(precision) >= large_enough_for_gpu && problem_with_gpu(files, precision).empty()) {
    // Nobody asked for the graphics chip, so if it fails, the processor can still do the work.
    try {
      model.gpu = gpu::make_runner(model);
    } catch (const Error&) {
    }
  }
  return model;
}

}  // namespace

LoadedModel::LoadedModel(const std::filesystem::path& folder, cpu::Precision precision, gpu::Choice where)
    : tokenizer(folder / "tokenizer.json"), model(load_if_it_fits(folder, precision, where)) {
  check_chat_format(folder / "tokenizer_config.json");
  if (tokenizer.size() != model.config.vocab_size) {
    throw Error(std::format("The files in {} don't belong together: the model has {} tokens, but its tokenizer has {}.",
                            folder.string(), model.config.vocab_size, tokenizer.size()));
  }
}

}  // namespace homefire
