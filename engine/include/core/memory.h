#pragma once

#include <cstdint>

namespace homefire {

// How much memory this computer has, for everything together.
std::uint64_t computer_memory();

// Whether a model of this size leaves enough memory for everything else. A computer without free memory
// comes to a standstill.
bool fits_in_memory(std::uint64_t needed, std::uint64_t computer = computer_memory());

// Throws Error, with an explanation, if it doesn't.
void check_memory(std::uint64_t needed, std::uint64_t computer = computer_memory());

}  // namespace homefire
