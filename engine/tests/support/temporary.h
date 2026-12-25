#pragma once

#include <filesystem>
#include <format>
#include <gtest/gtest.h>
#include <string_view>
#include <unistd.h>

namespace homefire::test {

// A place for a test's own files. The process number is part of the name, because two copies of the
// tests may run at the same time and must not touch each other's files.
inline std::filesystem::path temporary_path(std::string_view name) {
  return std::filesystem::path(::testing::TempDir()) / std::format("homefire-{}-{}", getpid(), name);
}

}  // namespace homefire::test
