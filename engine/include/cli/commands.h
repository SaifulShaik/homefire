#pragma once

#include <functional>

namespace CLI {
class App;
}

namespace homefire {

// Adds --threads, --instructions and --bits to a command that runs a model.
void add_computing_options(CLI::App& command);

// Each of these adds one command to the program. If the user asks for that command, `run` is set to
// the function that carries it out and returns the program's exit code.
void add_chat_command(CLI::App& app, std::function<int()>& run);
void add_compare_command(CLI::App& app, std::function<int()>& run);
void add_download_command(CLI::App& app, std::function<int()>& run);
void add_measure_command(CLI::App& app, std::function<int()>& run);
void add_serve_command(CLI::App& app, std::function<int()>& run);
void add_tokens_command(CLI::App& app, std::function<int()>& run);

}  // namespace homefire
