#include "core/sha256.h"

#include <gtest/gtest.h>

namespace homefire::test {
namespace {

std::string checksum_of(std::string_view text, std::size_t piece_size) {
  Sha256 checksum;
  for (std::size_t i = 0; i < text.size(); i += piece_size) {
    checksum.update(std::as_bytes(std::span(text.substr(i, piece_size))));
  }
  return checksum.finish();
}

// The expected values come from the standard's own examples.
TEST(Sha256, MatchesThePublishedExamples) {
  const struct {
    std::string text;
    const char* expected;
  } cases[] = {
      {"", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      {"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
      {"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
       "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
      {std::string(1'000'000, 'a'), "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"},
  };
  for (const auto& [text, expected] : cases) EXPECT_EQ(checksum_of(text, 1 << 20), expected);
}

// A download arrives in pieces of any size, and the pieces must not change the result.
TEST(Sha256, DoesNotDependOnThePieces) {
  std::string text;
  for (int i = 0; i < 1000; ++i) text += static_cast<char>(i * 7);
  for (std::size_t length : {55, 56, 63, 64, 65, 119, 120, 1000}) {
    const auto part = std::string_view(text).substr(0, length);
    for (std::size_t piece = 1; piece <= 130; ++piece) {
      ASSERT_EQ(checksum_of(part, piece), checksum_of(part, length)) << length << " bytes, " << piece << " at a time";
    }
  }
}

}  // namespace
}  // namespace homefire::test
