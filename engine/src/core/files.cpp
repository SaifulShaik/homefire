#include "core/files.h"

#include "core/error.h"

#include <cerrno>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <iterator>
#include <system_error>
#include <unistd.h>

namespace homefire {
namespace {

bool write_everything(int file, std::string_view content) {
  while (!content.empty()) {
    const auto written = ::write(file, content.data(), content.size());
    if (written < 0 && errno == EINTR) continue;
    if (written <= 0) return false;
    content.remove_prefix(static_cast<std::size_t>(written));
  }
  return true;
}

// Returns once the content is really on the disk, not just on its way.
bool reach_the_disk(int file) {
#if defined(F_FULLFSYNC)
  if (::fcntl(file, F_FULLFSYNC) == 0) return true;  // on a Mac, fsync alone doesn't wait for the disk itself
#endif
  return ::fsync(file) == 0;
}

}  // namespace

std::string read_file(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::string content{std::istreambuf_iterator<char>(file), {}};
  if (!file) throw Error(std::format("Can't read {}.", path.string()));
  return content;
}

void write_safely(const std::filesystem::path& path, std::string_view content) {
  // The process number is part of the name, in case Homefire runs twice.
  const std::filesystem::path temporary = std::format("{}.{}.tmp", path.string(), ::getpid());
  const int file = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  bool saved = file >= 0 && write_everything(file, content) && reach_the_disk(file);
  if (file >= 0) saved = ::close(file) == 0 && saved;

  // Renaming takes the place of the old file in a single step. That is what makes this safe.
  std::error_code problem;
  if (saved) std::filesystem::rename(temporary, path, problem);
  if (!saved || problem) {
    std::filesystem::remove(temporary, problem);
    throw Error(std::format("Can't save {}. Is the disk full?", path.string()));
  }
}

}  // namespace homefire
