#include "cli/commands.h"
#include "loader/catalog.h"
#include "sched/engine.h"
#include "server/server.h"

#include <CLI/CLI.hpp>

#include <csignal>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <unistd.h>

namespace homefire {
namespace {

int serve(const std::string& model, int port) {
  // Almost nothing is allowed inside a signal handler. So Ctrl-C is held back here, before any other thread
  // starts, and this thread waits for it below.
  sigset_t signals;
  sigemptyset(&signals);
  sigaddset(&signals, SIGINT);
  sigaddset(&signals, SIGTERM);
  pthread_sigmask(SIG_BLOCK, &signals, nullptr);

  Engine engine;
  Server server(engine, port);
  if (!model.empty()) {
    const auto folder = std::filesystem::weakly_canonical(find_model_folder(model));
    engine.load(folder.filename().string(), folder);
  }
  std::cout << std::format("Homefire is listening on http://127.0.0.1:{}. Press Ctrl-C to stop it.", server.port()) << std::endl;

  std::thread serving([&] {
    server.run();
    kill(getpid(), SIGTERM);  // if the server ends by itself, so should the program
  });
  int signal = 0;
  sigwait(&signals, &signal);
  engine.stop();
  server.stop();
  serving.join();
  std::cout << "\nHomefire has stopped." << std::endl;
  return 0;
}

}  // namespace

void add_serve_command(CLI::App& app, std::function<int()>& run) {
  struct Arguments {
    std::string model;
    int port = Server::usual_port;
  };
  const auto arguments = std::make_shared<Arguments>();
  CLI::App* command = app.add_subcommand("serve", "Let the app and other programs on this computer use a model");
  command->add_option("--model", arguments->model, "The model to load, by name or by the folder it is in");
  command->add_option("--port", arguments->port, "The port to listen on. 0 takes any free one")
      ->check(CLI::Range(0, 65535))->capture_default_str();
  command->callback([arguments, &run] { run = [arguments] { return serve(arguments->model, arguments->port); }; });
}

}  // namespace homefire
