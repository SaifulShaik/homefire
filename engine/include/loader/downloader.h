#pragma once

#include "loader/catalog.h"
#include "loader/download.h"

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace homefire {

// Downloads models into the usual folder, one at a time, on a thread of its own. Several threads can use
// this at the same time.
class Downloader {
 public:
  explicit Downloader(DownloadOptions options = {}) : options_(std::move(options)) {}
  ~Downloader() { stop(); }

  // Returns right away: true if this model is being downloaded now, or false if another one is.
  bool start(const KnownModel& model);

  // Ends the download, if there is one, and keeps what has arrived. Returns once that is done.
  void stop();

  // The model that is being downloaded, or nothing.
  std::string running() const;

  // Why the last download of a model ended early, or nothing.
  std::string problem(std::string_view model) const;

 private:
  void run(const KnownModel& model);

  const DownloadOptions options_;
  std::mutex control_;  // held while the thread is started or stopped
  std::thread thread_;
  std::atomic<bool> stopping_ = false;

  mutable std::mutex mutex_;  // protects what is below
  std::string running_;
  std::map<std::string, std::string, std::less<>> problems_;
};

}  // namespace homefire
