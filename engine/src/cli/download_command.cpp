#include "cli/commands.h"
#include "core/paths.h"
#include "loader/catalog.h"
#include "loader/download.h"
#include "loader/model_files.h"

#include <CLI/CLI.hpp>

#include <chrono>
#include <csignal>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <unistd.h>

namespace homefire {
namespace {

using Clock = std::chrono::steady_clock;

volatile std::sig_atomic_t stop_requested = 0;

void on_ctrl_c(int) {
  stop_requested = 1;
  std::signal(SIGINT, SIG_DFL);  // a second Ctrl-C ends the program at once
}

std::string readable_size(std::uint64_t bytes) {
  const auto size = static_cast<double>(bytes);
  return bytes < 1'000'000'000 ? std::format("{:.0f} MB", size / 1e6) : std::format("{:.2f} GB", size / 1e9);
}

std::string readable_time(double seconds) {
  return seconds < 90 ? std::format("{:.0f} s", seconds) : std::format("{:.0f} min", seconds / 60);
}

// On a screen, one line that keeps changing. In a file or another program, a new line for every tenth.
class ProgressDisplay {
 public:
  void show(const DownloadProgress& progress) {
    if (progress.checking) return;  // reading from the disk would make the speed look far too good
    const auto now = Clock::now();
    if (!start_) start_ = {now, progress.done};
    const auto tenth = 10 * progress.done / progress.total;
    if (on_screen_ ? now - last_shown_ < std::chrono::milliseconds(200) : tenth == last_tenth_) return;
    last_shown_ = now;
    last_tenth_ = tenth;

    std::string line = std::format("{:3}%  {} of {}", 100 * progress.done / progress.total,
                                   readable_size(progress.done), readable_size(progress.total));
    // Only what arrived in this run counts towards the speed, not what an earlier one left behind.
    const double seconds = std::chrono::duration<double>(now - start_->time).count();
    const double speed = static_cast<double>(progress.done - start_->done) / seconds;
    if (seconds > 1 && speed > 0) {
      line += std::format("  {:.1f} MB/s  {} left", speed / 1e6,
                          readable_time(static_cast<double>(progress.total - progress.done) / speed));
    }
    std::cout << (on_screen_ ? "\r\x1b[K" : "") << line << (on_screen_ ? "" : "\n") << std::flush;
  }

  void clear() {
    if (on_screen_) std::cout << "\r\x1b[K" << std::flush;
  }

 private:
  struct Start {
    Clock::time_point time;
    std::uint64_t done;
  };
  const bool on_screen_ = isatty(STDOUT_FILENO) != 0;
  std::optional<Start> start_;
  Clock::time_point last_shown_;
  std::uint64_t last_tenth_ = ~std::uint64_t{0};
};

int download(const std::string& name, const std::string& other_folder) {
  const KnownModel& model = find_known_model(name);
  const auto parent = other_folder.empty() ? models_folder() : std::filesystem::path(other_folder);
  const auto folder = parent / model.name;
  std::cout << std::format("{} ({})\n", model.name, readable_size(model.size()));
  // For the largest model this takes several seconds, which would otherwise look as if nothing happened.
  if (std::filesystem::exists(folder)) std::cout << "Checking what is already here...\n";
  std::cout << std::flush;

  std::signal(SIGINT, on_ctrl_c);
  ProgressDisplay display;
  DownloadOptions options;
  options.on_progress = [&](const DownloadProgress& progress) {
    display.show(progress);
    return stop_requested == 0;
  };
  const bool finished = download_model(model, folder, options);
  std::signal(SIGINT, SIG_DFL);
  display.clear();
  if (!finished) {
    std::cout << "Stopped. What has arrived is kept, so the same command continues from there.\n";
    return 130;  // what programs return by convention when Ctrl-C ends them
  }
  std::cout << "Every file is here and matches its checksum.\n";

  // Opening it now means that a model Homefire can't use is noticed right away, not at the first chat.
  const ModelFiles files(folder);
  std::size_t weights = 0;
  for (const auto& [tensor_name, tensor] : files.file.tensors()) weights += tensor.count();
  std::cout << std::format("The model opens: {} layers, {:.1f} million weights stored as {}.\nSaved in {}\n",
                           files.config.num_layers, static_cast<double>(weights) / 1e6,
                           name_of(files.weights.embeddings.type), folder.string());
  return 0;
}

}  // namespace

void add_download_command(CLI::App& app, std::function<int()>& run) {
  std::string names;
  for (const KnownModel& model : known_models()) {
    names += std::format("\n  {}, {}", model.name, readable_size(model.size()));
  }
  struct Arguments {
    std::string model;
    std::string folder;
  };
  const auto arguments = std::make_shared<Arguments>();
  CLI::App* command = app.add_subcommand("download", "Download a model, or continue a download that was interrupted");
  command->add_option("model", arguments->model, "The model to download. One of:" + names)->required();
  command->add_option("--folder", arguments->folder, "Keep models in this folder instead of the usual one");
  command->callback([arguments, &run] {
    run = [arguments] { return download(arguments->model, arguments->folder); };
  });
}

}  // namespace homefire
