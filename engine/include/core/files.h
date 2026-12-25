#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace homefire {

// The content of a file. Throws Error if it can't be read.
std::string read_file(const std::filesystem::path& path);

// Replaces a file all at once: even after a crash or a power cut, there is either the old content or the
// new one, but never a mix. Only the user can read the file. Throws Error if it can't be saved, and then the
// old content is still there.
void write_safely(const std::filesystem::path& path, std::string_view content);

}  // namespace homefire
