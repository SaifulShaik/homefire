#include "sched/generation.h"

#include "core/error.h"
#include "core/utf8.h"
#include "model/forward.h"
#include "support/models.h"

#include <gtest/gtest.h>

#include <algorithm>

namespace homefire::test {
namespace {

GenerationOptions greedy(std::size_t max_tokens) { return {.sampling = {.temperature = 0}, .max_tokens = max_tokens}; }

std::string finish(Generation& answer) {
  std::string text;
  while (answer.finish_reason() == FinishReason::none) text += answer.step();
  return text;
}

TokenId likeliest(const std::vector<float>& scores) {
  return static_cast<TokenId>(std::ranges::max_element(scores) - scores.begin());
}

class GreedyAnswer : public PromptTest {};

TEST_P(GreedyAnswer, IsTheSameAsPythons) {
  const LoadedModel loaded(folder(), cpu::Precision::float32);
  const auto expected = tokens<TokenId>("greedy_tokens");
  with_all_instructions([&] {
    Generation answer(loaded, tokens<TokenId>("token_ids"), greedy(expected.size()));
    finish(answer);
    const std::vector<TokenId> found(answer.tokens().begin(), answer.tokens().end());
    const auto same = static_cast<std::size_t>(std::ranges::mismatch(found, expected).in1 - found.begin());
    EXPECT_EQ(found, expected) << "the first " << same << " tokens are the same. Python's likeliest next token was "
                               << answers().at("greedy_gaps").floats.at(std::min(same, expected.size() - 1)) << " ahead";
    EXPECT_EQ(answer.finish_reason(), FinishReason::length);
  });
}

// The whole text goes through the model at once, so nothing that was worked out earlier is used again.
TEST_P(GreedyAnswer, IsTheSameWithoutTheCache) {
  const Model model{ModelFiles(folder())};
  auto text = tokens<TokenId>("token_ids");
  const auto first = text.size() - 1;
  const auto expected = tokens<TokenId>("greedy_tokens");
  text.insert(text.end(), expected.begin(), expected.end() - 1);
  KeyValueCache empty(model.config);
  const auto rows = forward(model, text, empty);
  std::vector<TokenId> found;
  for (std::size_t i = first; i < rows.rows; ++i) found.push_back(likeliest(score(model, rows.row(i))));
  EXPECT_EQ(found, expected);
}

INSTANTIATE_TEST_SUITE_P(Tiny, GreedyAnswer, tiny_prompts);
INSTANTIATE_TEST_SUITE_P(NeedsDownload, GreedyAnswer, downloaded_prompts);

class TinyGeneration : public ::testing::Test {
 protected:
  // What the model says without any limits, as tokens and as text.
  void SetUp() override {
    Generation answer(loaded_, prompt_, greedy(50));
    text_ = finish(answer);
    tokens_.assign(answer.tokens().begin(), answer.tokens().end());
  }

  const LoadedModel loaded_{HOMEFIRE_TEST_DATA "/tiny-grouped-tied"};
  const std::vector<TokenId> prompt_ = {3, 141, 59, 265, 358, 97, 93, 238};
  std::vector<TokenId> tokens_;
  std::string text_;
};

// The same as above, done the long way: every token means reading everything again from the start.
TEST_F(TinyGeneration, StartingOverForEveryTokenChangesNothing) {
  std::vector<TokenId> text = prompt_;
  for (const TokenId expected : tokens_) {
    KeyValueCache empty(loaded_.model.config);
    const auto rows = forward(loaded_.model, text, empty);
    text.push_back(likeliest(score(loaded_.model, rows.row(rows.rows - 1))));
    ASSERT_EQ(text.back(), expected);
  }
}

TEST_F(TinyGeneration, StreamsTheWholeText) {
  // The last character can be incomplete, and then it is left out.
  std::string whole = loaded_.tokenizer.decode(tokens_);
  whole.resize(whole.size() - unfinished_bytes(whole));
  EXPECT_EQ(text_, valid_utf8(whole));
}

TEST_F(TinyGeneration, EndsBeforeAStopToken) {
  auto options = greedy(50);
  options.stop_tokens = {tokens_[7]};
  const auto length = std::ranges::find(tokens_, tokens_[7]) - tokens_.begin();
  Generation answer(loaded_, prompt_, options);
  finish(answer);
  EXPECT_EQ(answer.finish_reason(), FinishReason::stop);
  EXPECT_EQ(std::ssize(answer.tokens()), length);
}

TEST_F(TinyGeneration, EndsBeforeAStopString) {
  auto options = greedy(50);
  options.stop_strings = {text_.substr(text_.size() / 2, 3)};
  Generation answer(loaded_, prompt_, options);
  EXPECT_EQ(finish(answer), text_.substr(0, text_.find(options.stop_strings[0])));
  EXPECT_EQ(answer.finish_reason(), FinishReason::stop);
  EXPECT_LT(answer.tokens().size(), tokens_.size());
}

// The last character is held back, because a stop string starts with it. The answer still has to end with it.
TEST_F(TinyGeneration, ShowsTextThatWasHeldBackWhenTheAnswerEnds) {
  const auto text_with = [&](GenerationOptions options) {
    Generation answer(loaded_, prompt_, std::move(options));
    return finish(answer);
  };
  for (const bool stop_token : {false, true}) {
    auto options = greedy(50);
    if (stop_token) options.stop_tokens = {tokens_[20]};
    const std::string expected = text_with(options);
    auto last = expected.size() - 1;
    while ((expected[last] & 0xC0) == 0x80) --last;  // back to the first byte of the character
    options.stop_strings = {expected.substr(last) + " and something that never comes"};
    EXPECT_EQ(text_with(options), expected);
  }
}

TEST_F(TinyGeneration, StopsWhenTheTextIsAsLongAsTheModelAllows) {
  const auto longest = static_cast<std::size_t>(loaded_.model.config.max_positions);
  Generation answer(loaded_, std::vector<TokenId>(longest - 3, 7), greedy(50));
  finish(answer);
  EXPECT_EQ(answer.finish_reason(), FinishReason::length);
  EXPECT_EQ(answer.tokens().size(), 3u);
  EXPECT_THROW(Generation(loaded_, std::vector<TokenId>(longest, 7), greedy(50)), Error);
}

TEST_F(TinyGeneration, TheSeedDecidesTheAnswer) {
  const auto answer_with = [&](std::uint64_t seed) {
    Generation answer(loaded_, prompt_, {.sampling = {.temperature = 1, .top_p = 1, .seed = seed}, .max_tokens = 20});
    finish(answer);
    return std::vector(answer.tokens().begin(), answer.tokens().end());
  };
  EXPECT_EQ(answer_with(1), answer_with(1));
  EXPECT_NE(answer_with(1), answer_with(2));
}

TEST_F(TinyGeneration, MeasuresItsSpeed) {
  Generation answer(loaded_, prompt_, greedy(10));
  EXPECT_EQ(answer.statistics().seconds_to_first_token, 0);
  finish(answer);
  const auto statistics = answer.statistics();
  EXPECT_EQ(statistics.prompt_tokens, prompt_.size());
  EXPECT_EQ(statistics.answer_tokens, 10u);
  EXPECT_GT(statistics.seconds_to_first_token, 0);
  EXPECT_GT(statistics.tokens_per_second, 0);
}

TEST_F(TinyGeneration, RefusesWhatMakesNoSense) {
  EXPECT_THROW(Generation(loaded_, {}, greedy(5)), Error);
  EXPECT_THROW(Generation(loaded_, prompt_, greedy(0)), Error);
  EXPECT_THROW(Generation(loaded_, prompt_, {.sampling = {.temperature = -1}}), Error);
  EXPECT_THROW(Generation(loaded_, prompt_, {.stop_strings = {""}}), Error);
}

}  // namespace
}  // namespace homefire::test
