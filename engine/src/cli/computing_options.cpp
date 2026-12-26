#include "cli/commands.h"
#include "core/workers.h"
#include "cpu/instructions.h"

#include <CLI/CLI.hpp>

#include <format>
#include <string>
#include <vector>

namespace homefire {

void add_computing_options(CLI::App& command) {
  command.add_option_function<int>("--threads", [](int count) { set_worker_count(static_cast<std::size_t>(count)); },
      std::format("How many processor cores to use. Usually {} on this computer", usual_worker_count()))
      ->check(CLI::Range(1, 256));

  std::vector<std::string> names;
  for (const cpu::Instructions* version : cpu::available_instructions()) names.emplace_back(version->name);
  command.add_option_function<std::string>("--instructions", cpu::set_instructions,
      std::format("Which of the processor's instructions to use for the math. Usually {} on this computer",
                  names.front()))
      ->check(CLI::IsMember(names));
}

}  // namespace homefire
