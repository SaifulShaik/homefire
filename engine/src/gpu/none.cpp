// For computers without Metal. The engine then uses the processor.
#include "core/error.h"
#include "gpu/runner.h"

namespace homefire::gpu {

bool is_available() { return false; }
std::string device_name() { return ""; }
std::uint64_t memory_limit() { return 0; }
bool can_run(const ModelConfig&) { return false; }
std::shared_ptr<Runner> make_runner(const Model&) { throw Error("This computer has no graphics chip that Homefire can use."); }

}  // namespace homefire::gpu
