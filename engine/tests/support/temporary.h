#pragma once

#include <cstdlib>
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

// While this exists, the user's data folder is an empty one that only this test uses. No test may ever touch
// the real one, because it holds the user's chats.
class PrivateHome {
 public:
  PrivateHome() : folder_(temporary_path("home")) {
    std::filesystem::remove_all(folder_);
    std::filesystem::create_directories(folder_);
    setenv("HOME", folder_.c_str(), 1);
    unsetenv("XDG_DATA_HOME");
  }
  ~PrivateHome() {
    // HOME stays where it is, so that something that still runs can't get to the real folder either.
    std::filesystem::remove_all(folder_);
  }
  const std::filesystem::path& folder() const { return folder_; }
  PrivateHome(const PrivateHome&) = delete;
  PrivateHome& operator=(const PrivateHome&) = delete;

 private:
  const std::filesystem::path folder_;
};

// Even a test that forgets to use PrivateHome can't get to the real folder: HOME leads nowhere from the start.
inline const int no_real_data = setenv("HOME", temporary_path("nowhere").c_str(), 1);

}  // namespace homefire::test
