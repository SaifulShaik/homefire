#include "core/memory.h"

#include "core/error.h"

#include <format>
#include <unistd.h>

namespace homefire {
namespace {

// Memory is counted in units of 1024 x 1024 x 1024 bytes, like on the label of a computer.
double gigabytes(std::uint64_t bytes) { return static_cast<double>(bytes) / (1 << 30); }

}  // namespace

std::uint64_t computer_memory() {
  const long pages = ::sysconf(_SC_PHYS_PAGES);
  const long page_size = ::sysconf(_SC_PAGESIZE);
  if (pages <= 0 || page_size <= 0) throw Error("Can't find out how much memory this computer has.");
  return static_cast<std::uint64_t>(pages) * static_cast<std::uint64_t>(page_size);
}

bool fits_in_memory(std::uint64_t needed, std::uint64_t computer) { return needed <= computer / 4 * 3; }

void check_memory(std::uint64_t needed, std::uint64_t computer) {
  if (fits_in_memory(needed, computer)) return;
  throw Error(std::format("This model is too large for this computer. It takes up {:.1f} GB of memory, and of the {:.0f} GB "
                          "here, a quarter has to stay free for everything else. Try a smaller model.",
                          gigabytes(needed), gigabytes(computer)));
}

}  // namespace homefire
