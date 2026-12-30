#include "cli/commands.h"
#include "core/workers.h"
#include "cpu/instructions.h"
#include "cpu/weights.h"
#include "gpu/runner.h"

#include <CLI/CLI.hpp>

#include <format>
#include <map>
#include <string>
#include <vector>

namespace homefire {

void add_computing_options(CLI::App& command) {
  static const std::map<std::string, gpu::Choice> choices = {
      {"auto", gpu::Choice::automatic}, {"cpu", gpu::Choice::processor}, {"gpu", gpu::Choice::graphics}};
  command.add_option_function<std::string>("--device", [](const std::string& name) { gpu::set_usual_choice(choices.at(name)); },
      "Where to run the model: on the processor (cpu) or the graphics chip (gpu). Usually auto, which takes the graphics "
      "chip for large models if it can run them, and the processor for small ones or with 32 bits")
      ->check(CLI::IsMember({"auto", "cpu", "gpu"}));

  command.add_option_function<int>("--threads", [](int count) { set_worker_count(static_cast<std::size_t>(count)); },
      std::format("How many processor cores to use. Usually {} on this computer", usual_worker_count()))
      ->check(CLI::Range(1, 256));

  std::vector<std::string> names;
  for (const cpu::Instructions* version : cpu::available_instructions()) names.emplace_back(version->name);
  command.add_option_function<std::string>("--instructions", cpu::set_instructions,
      std::format("Which of the processor's instructions to use for the math. Usually {} on this computer",
                  names.front()))
      ->check(CLI::IsMember(names));

  command.add_option_function<int>("--bits", [](int bits) { cpu::set_usual_precision(static_cast<cpu::Precision>(bits)); },
      std::format("How many bits to keep of each of the model's numbers: 32, 8 or 4. Fewer need less memory and are "
                  "faster, but less exact. Usually {}", static_cast<int>(cpu::usual_precision())))
      ->check(CLI::IsMember({32, 8, 4}));
}

}  // namespace homefire
