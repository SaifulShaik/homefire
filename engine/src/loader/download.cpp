#include "loader/download.h"

#include "core/error.h"
#include "core/sha256.h"
#include "core/version.h"

#include <curl/curl.h>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <memory>
#include <span>
#include <sys/file.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace homefire {
namespace {

namespace fs = std::filesystem;

constexpr int tries_without_progress = 5;

// Where a file is until it is complete.
fs::path unfinished(const fs::path& file) { return file.string() + ".part"; }

// Held during a download, because two at once would write into the same unfinished file and ruin it.
// The system releases it when the program ends, even after a crash.
class FolderLock {
 public:
  explicit FolderLock(const fs::path& folder) : handle_(::open(folder.c_str(), O_RDONLY | O_CLOEXEC)) {
    // Some network drives can't lock anything. That is no reason to refuse a download.
    if (handle_ >= 0 && ::flock(handle_, LOCK_EX | LOCK_NB) != 0 && errno == EWOULDBLOCK) {
      ::close(handle_);
      throw Error("This model is already being downloaded in another window.");
    }
  }
  ~FolderLock() {
    if (handle_ >= 0) ::close(handle_);
  }
  FolderLock(const FolderLock&) = delete;
  FolderLock& operator=(const FolderLock&) = delete;

 private:
  int handle_;
};

// A file and the checksum of everything in it so far. Keeping both together means a finished download
// doesn't have to be read again to check it.
class PartialFile {
 public:
  explicit PartialFile(fs::path path) : path_(std::move(path)) {}

  // Picks up whatever an earlier, interrupted download left behind. That takes several seconds for a large
  // model, so it returns false as soon as keep_going does.
  bool pick_up(const std::function<bool()>& keep_going) {
    std::ifstream earlier(path_, std::ios::binary);
    std::vector<char> buffer(1 << 20);
    while (earlier) {
      if (!keep_going()) return false;
      earlier.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
      count({buffer.data(), static_cast<std::size_t>(earlier.gcount())});
    }
    open(std::ios::app);
    return true;
  }

  std::uint64_t size() const { return size_; }

  bool append(std::span<const char> data) {
    if (!file_.write(data.data(), static_cast<std::streamsize>(data.size()))) return false;
    count(data);
    return true;
  }

  void start_over() {
    file_.close();
    checksum_ = {};
    size_ = 0;
    open(std::ios::trunc);
  }

  // Closes the file, and gives it its real name if it is exactly the expected one.
  void finish(const ModelFile& expected, const fs::path& target) {
    file_.close();
    if (file_.fail()) throw Error(std::format("Can't save {}. Is the disk full?", target.string()));
    if (size_ != expected.size || checksum_.finish() != expected.sha256) {
      fs::remove(path_);
      throw Error(std::format("{} arrived damaged, so it was thrown away. Try again to fetch a new copy.",
                              expected.name));
    }
    fs::rename(path_, target);
  }

 private:
  void open(std::ios::openmode mode) {
    file_.open(path_, std::ios::binary | std::ios::out | mode);
    if (!file_) throw Error(std::format("Can't write to {}.", path_.string()));
  }

  void count(std::span<const char> data) {
    checksum_.update(std::as_bytes(data));
    size_ += data.size();
  }

  fs::path path_;
  std::ofstream file_;
  Sha256 checksum_;
  std::uint64_t size_ = 0;
};

bool is_intact(const fs::path& path, const ModelFile& expected) {
  std::error_code problem;
  if (fs::file_size(path, problem) != expected.size || problem) return false;
  std::ifstream file(path, std::ios::binary);
  Sha256 checksum;
  std::vector<char> buffer(1 << 20);
  while (file) {
    file.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    checksum.update(std::as_bytes(std::span(buffer.data(), static_cast<std::size_t>(file.gcount()))));
  }
  return checksum.finish() == expected.sha256;
}

// What curl's callbacks need while data comes in.
struct Transfer {
  PartialFile& file;
  std::uint64_t expected_size;
  std::function<bool()> keep_going;
  bool too_long = false;
};

std::size_t on_data(char* data, std::size_t, std::size_t size, void* user) {
  auto& transfer = *static_cast<Transfer*>(user);
  // Returning less than `size` makes curl give up. Without this limit, a faulty server could fill the disk.
  transfer.too_long = transfer.file.size() + size > transfer.expected_size;
  return !transfer.too_long && transfer.file.append({data, size}) ? size : 0;
}

int on_tick(void* user, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  return static_cast<Transfer*>(user)->keep_going() ? 0 : 1;  // anything but 0 makes curl stop
}

struct Attempt {
  CURLcode result;
  long http_status;
  std::string problem;
};

Attempt fetch_the_rest(const std::string& url, Transfer& transfer) {
  static const CURLcode started = curl_global_init(CURL_GLOBAL_DEFAULT);  // needed once per program
  const std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
  if (started != CURLE_OK || !curl) throw Error("The system's download library (libcurl) doesn't start.");
  const auto set = [&](CURLoption option, auto value) { curl_easy_setopt(curl.get(), option, value); };

  // Everything travels encrypted. The one exception is the tests' own server, on this same computer.
  const char* protocol = url.starts_with("http://127.0.0.1:") ? "http" : "https";
  const std::string agent = std::format("homefire/{}", version());
  char problem[CURL_ERROR_SIZE] = "";
  set(CURLOPT_URL, url.c_str());
  set(CURLOPT_PROTOCOLS_STR, protocol);
  set(CURLOPT_REDIR_PROTOCOLS_STR, protocol);
  set(CURLOPT_FOLLOWLOCATION, 1L);  // Hugging Face passes large files on to another server
  set(CURLOPT_MAXREDIRS, 5L);
  set(CURLOPT_FAILONERROR, 1L);
  set(CURLOPT_USERAGENT, agent.c_str());
  set(CURLOPT_RESUME_FROM_LARGE, static_cast<curl_off_t>(transfer.file.size()));
  set(CURLOPT_WRITEFUNCTION, on_data);
  set(CURLOPT_WRITEDATA, &transfer);
  set(CURLOPT_NOPROGRESS, 0L);
  set(CURLOPT_XFERINFOFUNCTION, on_tick);
  set(CURLOPT_XFERINFODATA, &transfer);
  set(CURLOPT_ERRORBUFFER, problem);
  set(CURLOPT_NOSIGNAL, 1L);  // signals aren't safe once downloads run on their own thread
  set(CURLOPT_CONNECTTIMEOUT, 30L);
  // Gives up on a connection that has been silent for 30 seconds, so that a new one can take over.
  set(CURLOPT_LOW_SPEED_LIMIT, 1L);
  set(CURLOPT_LOW_SPEED_TIME, 30L);

  Attempt attempt{curl_easy_perform(curl.get()), 0, ""};
  curl_easy_getinfo(curl.get(), CURLINFO_RESPONSE_CODE, &attempt.http_status);
  attempt.problem = *problem != '\0' ? problem : curl_easy_strerror(attempt.result);
  return attempt;
}

// Tells problems that tend to pass, like a dropped connection, from those that would only repeat.
bool may_pass(const Attempt& attempt) {
  switch (attempt.result) {
    case CURLE_COULDNT_RESOLVE_HOST:
    case CURLE_COULDNT_CONNECT:
    case CURLE_OPERATION_TIMEDOUT:
    case CURLE_PARTIAL_FILE:
    case CURLE_GOT_NOTHING:
    case CURLE_SEND_ERROR:
    case CURLE_RECV_ERROR:
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_HTTP2:
    case CURLE_HTTP2_STREAM:
      return true;
    case CURLE_HTTP_RETURNED_ERROR:
      return attempt.http_status == 429 || attempt.http_status >= 500;
    default:
      return false;
  }
}

// Waits, but still notices quickly when the user wants to stop.
bool wait_for(std::chrono::milliseconds time, const std::function<bool()>& keep_going) {
  const auto end = std::chrono::steady_clock::now() + time;
  while (std::chrono::steady_clock::now() < end) {
    if (!keep_going()) return false;
    std::this_thread::sleep_for(std::min(time, std::chrono::milliseconds(100)));
  }
  return keep_going();
}

// Returns false if `report` did. It is given the number of bytes on disk, and whether they are still being
// checked.
bool download_file(const ModelFile& expected, const std::string& url, const fs::path& target,
                   std::chrono::milliseconds retry_wait, const std::function<bool(std::uint64_t, bool)>& report) {
  PartialFile file(unfinished(target));
  std::error_code nothing_yet;
  const auto left_behind = fs::file_size(unfinished(target), nothing_yet);
  if (!file.pick_up([&] { return report(nothing_yet ? 0 : left_behind, true); })) return false;
  if (file.size() > expected.size) file.start_over();

  int tries_left = tries_without_progress;
  bool started_over = false;
  while (file.size() < expected.size) {
    const std::uint64_t size_before = file.size();
    Transfer transfer{file, expected.size, [&] { return report(file.size(), false); }};
    const Attempt attempt = fetch_the_rest(url, transfer);

    if (transfer.too_long) file.start_over();  // not the right file, even if everything up to here looks fine
    if (attempt.result == CURLE_OK || transfer.too_long) break;  // finish() decides if it is the right file
    if (attempt.result == CURLE_ABORTED_BY_CALLBACK) return false;
    if (attempt.result == CURLE_WRITE_ERROR) {
      throw Error(std::format("Can't save {}. Is the disk full?", target.string()));
    }
    if (attempt.result == CURLE_RANGE_ERROR && !started_over) {
      // This server can only send whole files.
      file.start_over();
      started_over = true;
      continue;
    }
    if (file.size() > size_before) tries_left = tries_without_progress;
    if (!may_pass(attempt) || --tries_left == 0) {
      throw Error(std::format("Can't download {}: {}. Everything that has arrived is kept, so the next try "
                              "continues from there.",
                              expected.name, attempt.problem));
    }
    if (!wait_for(retry_wait, transfer.keep_going)) return false;
  }
  file.finish(expected, target);
  return true;
}

}  // namespace

bool download_model(const KnownModel& model, const fs::path& folder, const DownloadOptions& options) {
  std::error_code problem;
  fs::create_directories(folder, problem);
  if (problem) throw Error(std::format("Can't create the folder {}: {}.", folder.string(), problem.message()));
  const FolderLock lock(folder);

  std::uint64_t done = 0;
  std::uint64_t still_needed = 0;
  std::vector<const ModelFile*> missing;
  for (const ModelFile& file : model.files) {
    if (is_intact(folder / file.name, file)) {
      done += file.size;
      continue;
    }
    missing.push_back(&file);
    const auto arrived = fs::file_size(unfinished(folder / file.name), problem);
    still_needed += problem ? file.size : file.size - std::min(file.size, std::uint64_t{arrived});
  }

  const auto space = fs::space(folder, problem);
  if (!problem && space.available < still_needed) {
    throw Error(std::format("There isn't enough free disk space. This needs {:.2f} GB more, and {:.2f} GB is free.",
                            static_cast<double>(still_needed) / 1e9, static_cast<double>(space.available) / 1e9));
  }

  for (const ModelFile* file : missing) {
    const auto url = std::format("{}/{}/resolve/{}/{}", options.server, model.repository, model.revision, file->name);
    const auto report = [&](std::uint64_t size, bool checking) {
      return options.on_progress({done + size, model.size(), checking});
    };
    if (!download_file(*file, url, folder / file->name, options.retry_wait, report)) return false;
    done += file->size;
  }
  return true;
}

std::uint64_t downloaded_size(const KnownModel& model, const fs::path& folder) {
  std::uint64_t size = 0;
  for (const ModelFile& file : model.files) {
    std::error_code missing;
    auto arrived = fs::file_size(folder / file.name, missing);
    if (missing) arrived = fs::file_size(unfinished(folder / file.name), missing);
    if (!missing) size += std::min(std::uint64_t{arrived}, file.size);
  }
  return size;
}

void delete_model(const KnownModel& model, const fs::path& folder) {
  if (!fs::exists(folder)) return;
  std::error_code problem;
  {
    const FolderLock lock(folder);
    for (const ModelFile& file : model.files) {
      for (const fs::path& path : {folder / file.name, unfinished(folder / file.name)}) {
        fs::remove(path, problem);
        if (problem) throw Error(std::format("Can't delete {}: {}.", path.string(), problem.message()));
      }
    }
  }
  fs::remove(folder, problem);  // only works if it is empty, and otherwise it should stay
}

}  // namespace homefire
