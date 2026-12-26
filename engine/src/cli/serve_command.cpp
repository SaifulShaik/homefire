#include "cli/commands.h"
#include "core/error.h"
#include "core/paths.h"
#include "loader/catalog.h"
#include "sched/engine.h"
#include "server/server.h"

#include <CLI/CLI.hpp>

#include <csignal>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <spawn.h>
#include <string>
#include <thread>
#include <unistd.h>

extern char** environ;

namespace homefire {
namespace {

// Shows an address in the browser that this person normally uses. Returns false if that isn't possible.
bool open_in_browser(std::string address) {
#if defined(__APPLE__)
  std::string opener = "open";
#else
  std::string opener = "xdg-open";
#endif
  // This program holds back some signals. A browser that is started from here must not inherit that.
  posix_spawnattr_t attributes;
  posix_spawnattr_init(&attributes);
  sigset_t none;
  sigemptyset(&none);
  posix_spawnattr_setsigmask(&attributes, &none);
  posix_spawnattr_setflags(&attributes, POSIX_SPAWN_SETSIGMASK);
  char* const command[] = {opener.data(), address.data(), nullptr};
  pid_t process = 0;
  const int problem = posix_spawnp(&process, opener.c_str(), nullptr, &attributes, command, environ);
  posix_spawnattr_destroy(&attributes);
  return problem == 0;
}

int serve(const std::string& model, int port, bool open, const std::string& mirror) {
  const std::filesystem::path app = app_folder();
  if (open && app.empty()) {
    throw Error("The app isn't built yet. These two commands do that, in the project's folder:\n"
                "  npm --prefix app ci\n"
                "  npm --prefix app run build");
  }
  // Almost nothing is allowed inside a signal handler. So Ctrl-C is held back here, before any other thread
  // starts, and this thread waits for it below.
  sigset_t signals;
  sigemptyset(&signals);
  sigaddset(&signals, SIGINT);
  sigaddset(&signals, SIGTERM);
  pthread_sigmask(SIG_BLOCK, &signals, nullptr);

  Engine engine;
  DownloadOptions downloads;
  if (!mirror.empty()) downloads.server = mirror;
  Server server(engine, port, downloads, app);
  if (!model.empty()) {
    const auto folder = std::filesystem::weakly_canonical(find_model_folder(model));
    engine.load(folder.filename().string(), folder);
  }
  const std::string address = std::format("http://127.0.0.1:{}", server.port());
  std::cout << std::format("Homefire is listening on {}. Press Ctrl-C to stop it.", address) << std::endl;

  std::thread serving([&] {
    server.run();
    kill(getpid(), SIGTERM);  // if the server ends by itself, so should the program
  });
  if (open && !open_in_browser(address)) std::cout << "The browser can't be started from here. Open the address above yourself." << std::endl;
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
    bool open = false;
    std::string mirror;
  };
  const auto arguments = std::make_shared<Arguments>();
  CLI::App* command = app.add_subcommand("serve", "Run the chat app, and let other programs on this computer use a model");
  command->add_flag("--open", arguments->open, "Open the app in the browser");
  command->add_option("--model", arguments->model, "The model to load, by name or by the folder it is in");
  command->add_option("--port", arguments->port, "The port to listen on. 0 takes any free one")
      ->check(CLI::Range(0, 65535))->capture_default_str();
  add_computing_options(*command);
  // Safe with any address, because every file has to match the checksum that is built into this program.
  command->add_option("--mirror", arguments->mirror, "Download models from this copy of https://huggingface.co instead");
  command->callback([arguments, &run] { run = [arguments] { return serve(arguments->model, arguments->port, arguments->open, arguments->mirror); }; });
}

}  // namespace homefire
