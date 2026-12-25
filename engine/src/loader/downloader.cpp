#include "loader/downloader.h"

#include "core/paths.h"

#include <exception>

namespace homefire {

bool Downloader::start(const KnownModel& model) {
  const std::lock_guard control(control_);
  {
    const std::lock_guard lock(mutex_);
    if (!running_.empty()) return running_ == model.name;
    running_ = model.name;
    problems_.erase(running_);
  }
  if (thread_.joinable()) thread_.join();  // the download before this one, which has ended
  stopping_ = false;
  thread_ = std::thread([this, model] { run(model); });
  return true;
}

void Downloader::stop() {
  const std::lock_guard control(control_);
  stopping_ = true;
  if (thread_.joinable()) thread_.join();
}

std::string Downloader::running() const {
  const std::lock_guard lock(mutex_);
  return running_;
}

std::string Downloader::problem(std::string_view model) const {
  const std::lock_guard lock(mutex_);
  const auto found = problems_.find(model);
  return found == problems_.end() ? "" : found->second;
}

void Downloader::run(const KnownModel& model) {
  DownloadOptions options = options_;
  options.on_progress = [this](const DownloadProgress&) { return !stopping_; };
  std::string problem;
  try {
    download_model(model, models_folder() / model.name, options);
  } catch (const std::exception& error) {
    problem = error.what();
  }
  const std::lock_guard lock(mutex_);
  if (!problem.empty()) problems_[running_] = problem;
  running_.clear();
}

}  // namespace homefire
