// Several answers at the same time: they share the model and the memory for the cache, but nothing else.

#include "kv/cache.h"
#include "model/forward.h"
#include "sched/engine.h"
#include "sched/generation.h"

#include <gtest/gtest.h>

#include <chrono>
#include <format>
#include <map>
#include <random>
#include <thread>

namespace homefire::test {
namespace {

using namespace std::chrono_literals;
using Kind = Answer::Update::Kind;

const std::filesystem::path tiny = HOMEFIRE_TEST_DATA "/tiny-grouped-tied";

std::vector<TokenId> some_text(std::size_t length, TokenId first) {
  std::vector<TokenId> text(length);
  for (std::size_t i = 0; i < length; ++i) text[i] = (first + static_cast<TokenId>(i * i)) % 300;
  return text;
}

class CachePoolTest : public testing::Test {
 protected:
  // Puts a text of this many blocks into the pool, as if a conversation with it had just ended.
  void leave_behind(CachePool& pool, std::span<const TokenId> text) const {
    std::vector<std::shared_ptr<CacheBlock>> blocks;
    for (std::size_t i = 0; i < text.size() / cache_block; ++i) blocks.push_back(pool.take());
    pool.keep(text, blocks);
  }
  const ModelConfig config_ = read_config(tiny / "config.json");
};

TEST_F(CachePoolTest, HandsOutNoMoreThanThereIs) {
  CachePool pool(config_, 2);
  auto first = pool.take(), second = pool.take();
  ASSERT_TRUE(first && second);
  EXPECT_NE(first->id, second->id);
  EXPECT_EQ(first->numbers.size() * sizeof(float), CachePool::block_size(config_));
  EXPECT_FALSE(pool.take());
  EXPECT_EQ(pool.available(), 0u);
  first.reset();
  EXPECT_EQ(pool.used(), 1u);
  EXPECT_TRUE(pool.take());
}

TEST_F(CachePoolTest, FindsTheLongestKnownBeginning) {
  CachePool pool(config_, 100, 100);
  const auto text = some_text(5 * cache_block + 3, 1);
  leave_behind(pool, text);
  EXPECT_EQ(pool.kept(), 5u);
  EXPECT_EQ(pool.find(text).size(), 5u);
  EXPECT_EQ(pool.find(std::span(text).first(3 * cache_block - 1)).size(), 2u) << "only full blocks count";
  auto other = text;
  other[2 * cache_block + 5] += 1;
  EXPECT_EQ(pool.find(other).size(), 2u) << "from there on, everything is different";
  other = text;
  other[0] += 1;
  EXPECT_TRUE(pool.find(other).empty()) << "a block only fits after the same beginning";
  leave_behind(pool, text);
  EXPECT_EQ(pool.used(), 5u) << "the same text isn't kept twice";
}

TEST_F(CachePoolTest, ForgetsWhatWasUsedTheLongestTimeAgo) {
  CachePool pool(config_, 6, 4);
  const auto old = some_text(2 * cache_block, 1), recent = some_text(2 * cache_block, 2), last = some_text(cache_block, 3);
  leave_behind(pool, old);
  leave_behind(pool, recent);
  EXPECT_EQ(pool.find(old).size(), 2u);  // which makes `recent` the oldest
  leave_behind(pool, last);
  EXPECT_EQ(pool.kept(), 4u);
  EXPECT_EQ(pool.find(recent).size(), 1u) << "the end of a text goes before its beginning";
  EXPECT_EQ(pool.find(old).size(), 2u);

  // Conversations are more important than what is kept.
  const auto in_use = pool.find(last);
  std::vector<std::shared_ptr<CacheBlock>> blocks;
  while (auto block = pool.take()) blocks.push_back(std::move(block));
  EXPECT_EQ(blocks.size(), 5u) << "all but the one that is in use";
  EXPECT_EQ(pool.used(), 6u);
}

// Down to the last bit, although the texts have different lengths and some have a part in the cache already.
TEST(ForwardPassOfSeveralTexts, GivesEachTheSameAsAlone) {
  for (const auto precision : {cpu::Precision::float32, cpu::Precision::eight_bit}) {
    const Model model(ModelFiles(tiny), precision);
    const std::vector<std::pair<std::size_t, std::size_t>> lengths = {{0, 1}, {40, 1}, {15, 32}, {0, 7}, {16, 3}};  // earlier, new
    std::vector<std::vector<TokenId>> texts;
    std::vector<KeyValueCache> caches;
    std::vector<TextPart> parts;
    std::vector<float> expected;
    const auto shared = std::make_shared<CachePool>(model.config);
    caches.reserve(lengths.size());
    for (std::size_t i = 0; i < lengths.size(); ++i) {
      const auto [earlier, added] = lengths[i];
      texts.push_back(some_text(earlier + added, static_cast<TokenId>(i)));
      const auto text = std::span(texts.back());
      KeyValueCache alone(model.config);
      caches.emplace_back(shared);
      if (earlier > 0) {
        forward(model, text.first(earlier), alone);
        forward(model, text.first(earlier), caches.back());
      }
      const auto rows = forward(model, text.subspan(earlier), alone);
      expected.insert(expected.end(), rows.values.begin(), rows.values.end());
    }
    for (std::size_t i = 0; i < lengths.size(); ++i) parts.push_back({std::span(texts[i]).subspan(lengths[i].first), &caches[i]});
    const auto rows = forward(model, parts);
    EXPECT_EQ(rows.values, expected);
    const auto scores = score(model, rows);
    for (std::size_t i = 0; i < rows.rows; ++i) {
      const auto row = scores.row(i);
      EXPECT_EQ(std::vector(row.begin(), row.end()), score(model, rows.row(i)));
    }
  }
}

struct Result {
  std::string text;
  GenerationStatistics statistics;
  Kind end;
  bool operator==(const Result& other) const { return text == other.text && end == other.end; }
};

std::ostream& operator<<(std::ostream& out, const Result& result) { return out << static_cast<int>(result.end) << ' ' << result.text; }

Result result_of(Answer& answer) {
  Result result{};
  while (const auto update = answer.next(20s)) {
    if (update->kind == Kind::started) continue;
    result.text += update->text;
    if (update->kind == Kind::text) continue;
    result.statistics = update->statistics;
    result.end = update->kind;
    return result;
  }
  ADD_FAILURE() << "the answer never ended";
  return result;
}

class EngineWithManyAnswers : public testing::Test {
 protected:
  static void load(Engine& engine) {
    engine.load("tiny", tiny);
    for (int i = 0; i < 1000 && engine.status().state != EngineStatus::State::ready; ++i) std::this_thread::sleep_for(5ms);
    ASSERT_EQ(engine.status().state, EngineStatus::State::ready);
  }
  static std::vector<ChatMessage> messages(int i) {
    std::string question = std::format("is {}", 40 + i);
    for (int word = 0; word < i * 5; ++word) question += std::format(" {}", word * i);
    return {{"user", question}};
  }
  static std::shared_ptr<Answer> ask(Engine& engine, int i, std::size_t tokens = 100) {
    return engine.ask("tiny", messages(i), {.sampling = {.temperature = 0}, .max_tokens = tokens});
  }
  // The answers to the first questions, each written by a model that does nothing else.
  std::vector<Result> alone(int count) const {
    const LoadedModel loaded(tiny);
    std::vector<Result> results;
    for (int i = 0; i < count; ++i) {
      Generation answer(loaded, chat_prompt(loaded.tokenizer, messages(i)),
                        {.sampling = {.temperature = 0}, .max_tokens = 100, .stop_tokens = end_of_answer(loaded.tokenizer)});
      Result result{"", {}, Kind::finished};
      while (answer.finish_reason() == FinishReason::none) result.text += answer.step();
      results.push_back(std::move(result));
    }
    return results;
  }
  // Every block is either kept for later or free.
  static void expect_no_leaks(const Engine& engine) {
    for (int i = 0; i < 1000 && engine.status().running + engine.status().waiting > 0; ++i) std::this_thread::sleep_for(5ms);
    const EngineStatus status = engine.status();
    EXPECT_EQ(status.running + status.waiting, 0u);
    EXPECT_EQ(status.cache_used, status.cache_kept);
    EXPECT_LE(status.cache_used, status.cache_total);
  }
};

TEST_F(EngineWithManyAnswers, GivesEachTheSameAnswerAsAlone) {
  const auto expected = alone(8);
  Engine engine;
  load(engine);
  std::vector<std::shared_ptr<Answer>> answers;
  for (int i = 0; i < 8; ++i) answers.push_back(ask(engine, i));
  for (int i = 0; i < 8; ++i) EXPECT_EQ(result_of(*answers[static_cast<std::size_t>(i)]), expected[static_cast<std::size_t>(i)]) << "question " << i;
  std::size_t most_together = 0, most_written = 0;
  for (const Step& step : engine.steps().since(0)) {
    most_together = std::max(most_together, step.running);
    most_written = std::max(most_written, step.written);
  }
  EXPECT_EQ(most_together, 8u);
  EXPECT_GT(most_written, 4u) << "one step writes for several answers";
  expect_no_leaks(engine);
}

// There is only room for about two of these at once. So the others are paused and continue later.
TEST_F(EngineWithManyAnswers, GivesTheSameAnswersWithTooLittleMemory) {
  const auto expected = alone(8);
  Engine engine({.running = 8, .cache_blocks = 24});
  load(engine);
  std::vector<std::shared_ptr<Answer>> answers;
  for (int i = 0; i < 8; ++i) answers.push_back(ask(engine, i));
  for (int i = 0; i < 8; ++i) EXPECT_EQ(result_of(*answers[static_cast<std::size_t>(i)]), expected[static_cast<std::size_t>(i)]) << "question " << i;
  bool paused = false;
  std::size_t before = 0;
  for (const Step& step : engine.steps().since(0)) {
    paused = paused || (step.waiting > before);  // nobody asks any more, so only a pause makes this grow
    before = step.waiting;
  }
  EXPECT_TRUE(paused);
  expect_no_leaks(engine);
}

TEST_F(EngineWithManyAnswers, LetsGoOfAPausedAnswerThatIsCancelled) {
  Engine engine({.running = 2, .cache_blocks = 14});  // too few for both of these
  load(engine);
  const auto older = ask(engine, 1, 500), newer = ask(engine, 2, 500);
  EXPECT_TRUE([&] {
    for (int i = 0; i < 100'000; ++i) {
      const auto steps = engine.steps().since(0);
      if (!steps.empty() && steps.back().running == 1 && steps.back().waiting == 1 && steps.back().read == 0) return true;
      std::this_thread::sleep_for(50us);
    }
    return false;
  }()) << "it was never paused";
  engine.cancel(*newer);
  EXPECT_EQ(result_of(*older).end, Kind::finished);
  EXPECT_EQ(engine.steps().since(0).back().waiting, 0u) << "it kept its place";
  expect_no_leaks(engine);
}

TEST_F(EngineWithManyAnswers, KnowsTheLimitOfItsMemory) {
  Engine engine({.running = 2, .cache_blocks = 6});  // 96 tokens
  load(engine);
  EXPECT_EQ(result_of(*ask(engine, 7)).end, Kind::too_long);
  const Result cut_off = result_of(*ask(engine, 0, 500));
  EXPECT_EQ(cut_off.end, Kind::finished);
  EXPECT_LE(cut_off.statistics.prompt_tokens + cut_off.statistics.answer_tokens, 96u);
  expect_no_leaks(engine);
}

TEST_F(EngineWithManyAnswers, LosesNoBlocksWhenAnswersAreCancelled) {
  std::mt19937 random(3);
  Engine engine({.running = 8, .cache_blocks = 40});
  load(engine);
  std::vector<std::shared_ptr<Answer>> open;
  int cancelled = 0;
  for (int i = 0; i < 200; ++i) {
    std::shared_ptr<Answer> answer;
    while (!(answer = ask(engine, static_cast<int>(random() % 8), 1 + random() % 60))) std::this_thread::sleep_for(1ms);
    open.push_back(std::move(answer));
    if (random() % 2 == 0) std::this_thread::sleep_for(std::chrono::microseconds(random() % 3000));
    if (random() % 2 == 0) {
      engine.cancel(*open[random() % open.size()]);
      ++cancelled;
    }
  }
  expect_no_leaks(engine);
  EXPECT_GT(cancelled, 50);
  EXPECT_EQ(result_of(*ask(engine, 3)), alone(4)[3]) << "and it still answers as before";
}

TEST_F(EngineWithManyAnswers, DoesNotReadTheSameBeginningTwice) {
  Engine engine;
  load(engine);
  const auto first = result_of(*ask(engine, 6));
  EXPECT_EQ(first.statistics.reused_tokens, 0u);
  const auto again = result_of(*ask(engine, 6));
  EXPECT_EQ(again, first);
  EXPECT_EQ(again.statistics.reused_tokens, (first.statistics.prompt_tokens - 1) / cache_block * cache_block);

  // A new question after the first answer.
  const auto short_one = result_of(*ask(engine, 3, 30));
  auto chat = messages(3);
  chat.push_back({"assistant", short_one.text});
  chat.push_back({"user", "is 9"});
  const GenerationOptions options{.sampling = {.temperature = 0}, .max_tokens = 20};
  const auto next = result_of(*engine.ask("tiny", chat, options));
  EXPECT_EQ(next.end, Kind::finished);
  EXPECT_GE(next.statistics.reused_tokens, short_one.statistics.prompt_tokens / cache_block * cache_block);
  Engine fresh;
  load(fresh);
  EXPECT_EQ(result_of(*fresh.ask("tiny", chat, options)), next);
  expect_no_leaks(engine);
}

}  // namespace
}  // namespace homefire::test
