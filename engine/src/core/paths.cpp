#include "core/paths.h"

#include "core/error.h"

#include <cstdlib>

namespace homefire {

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

}  // namespace homefire
