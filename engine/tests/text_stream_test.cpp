#include "tokenizer/text_stream.h"

#include "core/error.h"
#include "core/utf8.h"
#include "support/models.h"

#include <gtest/gtest.h>

namespace homefire::test {
namespace {

std::string to_utf8(char32_t code) {
  const auto byte = [](char32_t value) { return static_cast<char>(value); };
  if (code < 0x80) return {byte(code)};
  if (code < 0x800) return {byte(0xC0 | code >> 6), byte(0x80 | (code & 0x3F))};
  if (code < 0x10000) return {byte(0xE0 | code >> 12), byte(0x80 | (code >> 6 & 0x3F)), byte(0x80 | (code & 0x3F))};
  return {byte(0xF0 | code >> 18), byte(0x80 | (code >> 12 & 0x3F)), byte(0x80 | (code >> 6 & 0x3F)), byte(0x80 | (code & 0x3F))};
}

TEST(Utf8, KnowsWhetherACharacterIsComplete) {
  for (char32_t code = 0; code <= 0x10FFFF; ++code) {
    if (code >= 0xD800 && code <= 0xDFFF) continue;
    const std::string character = to_utf8(code);
    ASSERT_EQ(valid_utf8(character), character) << std::hex << static_cast<std::uint32_t>(code);
    ASSERT_EQ(unfinished_bytes("a" + character), 0u) << std::hex << static_cast<std::uint32_t>(code);
    for (std::size_t size = 1; size < character.size(); ++size) {
      ASSERT_EQ(unfinished_bytes("a" + character.substr(0, size)), size) << std::hex << static_cast<std::uint32_t>(code);
    }
  }
}

TEST(Utf8, DoesNotWaitForBytesThatCannotHelp) {
  for (const std::string bytes : {"", "\x80", "\xC0", "\xC1", "\xE0\x80", "\xED\xA0", "\xF0\x80", "\xF4\x90", "\xF5", "\xFF", "\xE2\x82\x41"}) {
    EXPECT_EQ(unfinished_bytes(bytes), 0u) << bytes.size() << " bytes, the first one is " << (bytes.empty() ? 0 : bytes[0] & 0xFF);
  }
  EXPECT_EQ(valid_utf8("a\xFF" "b\xE2\x82"), "a\uFFFDb\uFFFD\uFFFD");
}

class TinyTextStream : public ::testing::Test {
 protected:
  // The pieces of text that come out while these tokens go in, and what comes out at the end.
  static std::vector<std::string> pieces(TextStream& stream, std::span<const TokenId> tokens) {
    std::vector<std::string> result;
    for (const TokenId token : tokens) result.push_back(stream.add(token));
    result.push_back(stream.finish());
    return result;
  }
  static std::string joined(const std::vector<std::string>& pieces) {
    std::string result;
    for (const auto& piece : pieces) result += piece;
    return result;
  }
  TokenId token_for(std::string_view bytes) const {
    for (TokenId token = 0; token < tokenizer_.size(); ++token) {
      if (!tokenizer_.is_special(token) && tokenizer_.bytes_of(token) == bytes) return token;
    }
    throw std::runtime_error("no such token");
  }

  const Tokenizer tokenizer_{HOMEFIRE_TEST_DATA "/tiny-grouped-tied/tokenizer.json"};
};

TEST_F(TinyTextStream, HoldsBackACharacterUntilItIsComplete) {
  TextStream stream(tokenizer_, {});
  EXPECT_EQ(stream.add(token_for("\xF0")), "");
  EXPECT_EQ(stream.add(token_for("\x9F")), "");
  EXPECT_EQ(stream.add(token_for("\x8D")), "");
  EXPECT_EQ(stream.add(token_for("\x95")), "🍕");
  EXPECT_EQ(stream.add(token_for("\xF0")), "");
  EXPECT_EQ(stream.finish(), "") << "a character that never became complete";
}

TEST_F(TinyTextStream, ReplacesBytesThatAreNoCharacter) {
  TextStream stream(tokenizer_, {});
  EXPECT_EQ(stream.add(token_for("\x9F")), "\uFFFD");
  EXPECT_EQ(stream.add(token_for("\xE2")), "");
  EXPECT_EQ(stream.add(token_for("a")), "\uFFFDa");
}

TEST_F(TinyTextStream, EndsRightBeforeAStopString) {
  for (const std::string text : {"one STOP two", "one STOP", "STOP", "one SSTOP", "one STOSTOP", "one ST STOP"}) {
    TextStream stream(tokenizer_, {"STOP"});
    EXPECT_EQ(joined(pieces(stream, tokenizer_.encode(text))), text.substr(0, text.find("STOP"))) << text;
    EXPECT_TRUE(stream.stopped()) << text;
    EXPECT_EQ(stream.add(token_for("a")), "") << "nothing comes after it";
  }
}

TEST_F(TinyTextStream, HoldsBackTextThatCouldBecomeAStopString) {
  TextStream stream(tokenizer_, {"STOP", "\n\n"});
  std::string shown;
  for (const TokenId token : tokenizer_.encode("a ST")) shown += stream.add(token);
  EXPECT_EQ(shown, "a ");
  for (const TokenId token : tokenizer_.encode("ART\n")) shown += stream.add(token);
  EXPECT_EQ(shown, "a START");
  EXPECT_EQ(stream.finish(), "\n");
  EXPECT_FALSE(stream.stopped());
}

TEST_F(TinyTextStream, EndsAtTheFirstOfSeveralStopStrings) {
  TextStream stream(tokenizer_, {"three", "two"});
  EXPECT_EQ(joined(pieces(stream, tokenizer_.encode("one two three"))), "one ");
}

TEST_F(TinyTextStream, RefusesStopStringsThatAreNotText) {
  EXPECT_THROW(TextStream(tokenizer_, {"a", ""}), Error);
  EXPECT_THROW(TextStream(tokenizer_, {"\x95"}), Error);
}

class TextStreamOfModel : public ModelTest {};

TEST_P(TextStreamOfModel, GivesTheSameTextAsAllTokensTogether) {
  const Tokenizer tokenizer(folder() / "tokenizer.json");
  const auto expected = read_json(answers() / "tokenizer.json");
  std::size_t held_back = 0;
  for (const auto& entry : expected["texts"]) {
    const auto tokens = entry["ids"].get<std::vector<TokenId>>();
    TextStream stream(tokenizer, {"a stop string that never comes"});
    std::string text;
    for (const TokenId token : tokens) {
      const std::string piece = stream.add(token);
      ASSERT_EQ(valid_utf8(piece), piece);
      held_back += piece.empty();
      text += piece;
    }
    ASSERT_EQ(text + stream.finish(), valid_utf8(tokenizer.decode(tokens)));
  }
  EXPECT_GT(held_back, 0u);
}

INSTANTIATE_TEST_SUITE_P(Tiny, TextStreamOfModel, tiny_models);
INSTANTIATE_TEST_SUITE_P(NeedsDownload, TextStreamOfModel, downloaded_models);

}  // namespace
}  // namespace homefire::test
