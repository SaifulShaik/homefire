// Tests use the processor, unless HOMEFIRE_TEST_DEVICE says "gpu". CMakeLists.txt runs some of them both ways.
#include "gpu/runner.h"

#include <cstdlib>
#include <string_view>

namespace {

[[maybe_unused]] const bool chosen = [] {
  using homefire::gpu::Choice;
  const char* const device = std::getenv("HOMEFIRE_TEST_DEVICE");
  const bool gpu = device && std::string_view(device) == "gpu" && homefire::gpu::is_available();
  homefire::gpu::set_usual_choice(gpu ? Choice::graphics : Choice::processor);
  return true;
}();

}  // namespace
