#include "loader/mapped_file.h"

#include "core/error.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <format>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace homefire {

MappedFile::MappedFile(const std::filesystem::path& path) {
  const int file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (file < 0) throw Error(std::format("Can't open {}: {}.", path.string(), std::strerror(errno)));

  struct stat info {};
  if (::fstat(file, &info) != 0 || !S_ISREG(info.st_mode)) {
    ::close(file);
    throw Error(std::format("{} isn't a file.", path.string()));
  }
  const auto size = static_cast<std::size_t>(info.st_size);

  // The system refuses to map an empty file. Leaving it empty lets the caller say what is wrong with it.
  void* start = size == 0 ? nullptr : ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, file, 0);
  const int problem = errno;
  ::close(file);  // the mapping stays valid without it
  if (start == MAP_FAILED) throw Error(std::format("Can't read {}: {}.", path.string(), std::strerror(problem)));
  bytes_ = {static_cast<const std::byte*>(start), size};
}

MappedFile::~MappedFile() {
  if (!bytes_.empty()) ::munmap(const_cast<std::byte*>(bytes_.data()), bytes_.size());
}

}  // namespace homefire
