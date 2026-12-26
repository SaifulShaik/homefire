#include "cli/commands.h"
#include "core/error.h"
#include "core/version.h"

#include <CLI/CLI.hpp>

#include <exception>
#include <format>
#include <functional>
#include <iostream>

int main(int argc, char** argv) {
  CLI::App app("Homefire runs AI chat models on your own computer.", "homefire");
  app.set_version_flag("--version", std::format("homefire {}", homefire::version()));
  app.require_subcommand(1);

  std::function<int()> run;
  homefire::add_compare_command(app, run);
  homefire::add_download_command(app, run);
  homefire::add_chat_command(app, run);
  homefire::add_serve_command(app, run);
  homefire::add_tokens_command(app, run);
  homefire::add_measure_command(app, run);

  if (argc == 1) {
    std::cout << app.help();
    return 0;
  }
  CLI11_PARSE(app, argc, argv);
  try {
    return run();
  } catch (const homefire::Error& problem) {
    std::cerr << "homefire: " << problem.what() << '\n';
  } catch (const std::exception& problem) {
    std::cerr << "homefire: something unexpected went wrong: " << problem.what() << '\n';
  }
  return 1;
}
