#pragma once

#include "loader/catalog.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace homefire {

struct DownloadProgress {
  std::uint64_t done = 0;  // bytes of the whole model that are on disk
  std::uint64_t total = 0;
  bool checking = false;  // still looking at what an earlier download left behind
};

struct DownloadOptions {
  // Called several times a second. Returning false stops the download but keeps what has arrived.
  std::function<bool(const DownloadProgress&)> on_progress = [](const DownloadProgress&) { return true; };

  // The tests change these two, to use a server of their own and to not wait between tries.
  std::string server = "https://huggingface.co";
  std::chrono::milliseconds retry_wait = std::chrono::seconds(2);
};

// Downloads a model into a folder. Files that are already there and intact are left alone, and a
// half-finished one continues where it stopped. A file gets its real name only once its checksum is
// right, so a file with that name can be relied on. Returns false if on_progress stopped the download,
// and throws Error if it can't be finished.
bool download_model(const KnownModel& model, const std::filesystem::path& folder,
                    const DownloadOptions& options = {});

// How much of a model is in this folder already, in bytes. Works during a download too.
std::uint64_t downloaded_size(const KnownModel& model, const std::filesystem::path& folder);

// Deletes a model's files, also the unfinished ones, but nothing else that somebody put into the folder.
// Throws Error if that doesn't work, or if the model is being downloaded.
void delete_model(const KnownModel& model, const std::filesystem::path& folder);

}  // namespace homefire
