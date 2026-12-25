#include "core/version.h"

namespace homefire {

// The number comes from project() in engine/CMakeLists.txt, so it is written in only one place.
std::string_view version() { return HOMEFIRE_VERSION; }

}  // namespace homefire
