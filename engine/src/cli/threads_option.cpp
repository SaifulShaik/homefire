#include "cli/commands.h"
#include "core/workers.h"

#include <CLI/CLI.hpp>

#include <format>
#include <string>

namespace homefire {

void add_threads_option(CLI::App& command) {
  command.add_option_function<int>("--threads", [](int count) { set_worker_count(static_cast<std::size_t>(count)); },
      std::format("How many processor cores to use. Usually {} on this computer", usual_worker_count()))
      ->check(CLI::Range(1, 256));
}

}  // namespace homefire
