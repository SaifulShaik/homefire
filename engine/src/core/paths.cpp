#include "core/paths.h"

#include "core/error.h"

#include <cstdint>
#include <cstdlib>
#include <string>
#include <system_error>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace homefire {
namespace {

// The folder that this program itself is in, or an empty path if the system doesn't say.
std::filesystem::path program_folder() {
#if defined(__APPLE__)
  std::uint32_t size = 0;
  _NSGetExecutablePath(nullptr, &size);
  std::string path(size, '\0');
  if (_NSGetExecutablePath(path.data(), &size) != 0) return {};
#else
  const std::string path = "/proc/self/exe";
#endif
  std::error_code problem;
  return std::filesystem::canonical(path.c_str(), problem).parent_path();
}

}  // namespace

std::filesystem::path user_data_folder() {
  const char* home = std::getenv("HOME");
  if (home == nullptr || *home == '\0') throw Error("Can't find your home folder, because HOME isn't set.");
#if defined(__APPLE__)
  return std::filesystem::path(home) / "Library" / "Application Support" / "Homefire";
#else
  // Linux systems let people move this folder.
  const char* data = std::getenv("XDG_DATA_HOME");
  if (data != nullptr && *data != '\0') return std::filesystem::path(data) / "homefire";
  return std::filesystem::path(home) / ".local" / "share" / "homefire";
#endif
}

std::filesystem::path models_folder() { return user_data_folder() / "models"; }

std::filesystem::path app_folder() {
  const std::filesystem::path program = program_folder();
  if (program.empty()) return {};
  for (const auto& folder : {program / "app", program.parent_path() / "app" / "dist"}) {
    std::error_code problem;
    if (std::filesystem::exists(folder / "index.html", problem)) return folder;
  }
  return {};
}

}  // namespace homefire
