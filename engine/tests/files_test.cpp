#include "core/files.h"

#include "core/error.h"
#include "core/memory.h"
#include "support/temporary.h"

#include <gtest/gtest.h>

namespace homefire::test {
namespace {

namespace fs = std::filesystem;

class Files : public ::testing::Test {
 protected:
  void SetUp() override {
    fs::remove_all(folder_);
    fs::create_directories(folder_);
  }
  void TearDown() override {
    fs::permissions(folder_, fs::perms::owner_all);
    fs::remove_all(folder_);
  }
  const fs::path folder_ = temporary_path("files");
};

TEST_F(Files, ReplacesAFileAndLeavesNothingElse) {
  const fs::path path = folder_ / "chat.json";
  for (const std::string& content : {std::string("first"), std::string(3'000'000, 'x'), std::string(), std::string("a\0b", 3)}) {
    write_safely(path, content);
    EXPECT_TRUE(read_file(path) == content);
    EXPECT_EQ(std::distance(fs::directory_iterator(folder_), {}), 1);
    EXPECT_EQ(fs::status(path).permissions(), fs::perms::owner_read | fs::perms::owner_write) << "only for the user";
  }
}

TEST_F(Files, KeepsTheOldContentIfItCannotSave) {
  const fs::path path = folder_ / "chat.json";
  write_safely(path, "old");
  fs::permissions(folder_, fs::perms::owner_read | fs::perms::owner_exec);
  EXPECT_THROW(write_safely(path, "new"), Error);
  EXPECT_EQ(read_file(path), "old");
  EXPECT_THROW(write_safely(folder_ / "missing" / "chat.json", "new"), Error);
  EXPECT_THROW(read_file(folder_ / "missing.json"), Error);
}

TEST(Memory, LeavesAQuarterForEverythingElse) {
  constexpr std::uint64_t gigabyte = 1 << 30;
  EXPECT_TRUE(fits_in_memory(6 * gigabyte, 8 * gigabyte));
  EXPECT_FALSE(fits_in_memory(6 * gigabyte + 1, 8 * gigabyte));
  EXPECT_NO_THROW(check_memory(gigabyte, 8 * gigabyte));
  EXPECT_THROW(check_memory(7 * gigabyte, 8 * gigabyte), Error);
  EXPECT_GT(computer_memory(), gigabyte / 4);
}

}  // namespace
}  // namespace homefire::test
