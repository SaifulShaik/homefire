#pragma once

#include "core/queue.h"
#include "model/loaded_model.h"
#include "sched/generation.h"
#include "sched/step_log.h"
#include "tokenizer/chat.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace homefire {

// One answer. It is shared by the thread that asked for it and the engine thread, which writes it.
class Answer {
 public:
  struct Update {
    enum class Kind {
      started,   // the engine has accepted the question. If it does, this comes first
      text,      // `text` is new
      finished,  // the answer is complete. `finish_reason` and `statistics` are filled in
      too_long,  // the conversation doesn't fit into the model. `text` says so
      refused,   // the question can't be answered. `text` says what is wrong with it
      failed,    // something went wrong that has nothing to do with the question. `text` says what
    };
    Kind kind;
    std::string text = {};
    FinishReason finish_reason = FinishReason::none;
    GenerationStatistics statistics = {};
    std::vector<WrittenToken> tokens = {};  // for `text`: the tokens, if the question asks for their chances
    std::size_t dropped_messages = 0;  // for `started`: how many of the oldest ones the model won't see
  };

  // The next piece of news, or nothing if there is none for a while.
  std::optional<Update> next(std::chrono::milliseconds longest) { return updates_.pop(longest); }

 private:
  friend class Engine;
  Queue<Update> updates_;
  std::atomic<bool> cancelled_ = false;
};

struct EngineStatus {
  enum class State { no_model, loading, ready, failed };
  State state = State::no_model;
  std::string model;        // the one that is in use, or that should be
  std::string problem;      // why it couldn't be loaded
  std::string gpu;          // the name of the graphics chip that runs the model, or nothing if the processor does
  std::size_t running = 0;  // answers that are being written
  std::size_t waiting = 0;  // answers that wait for their turn
  std::size_t cache_used = 0;   // blocks of the cache that belong to a conversation, or are kept for a later one
  std::size_t cache_kept = 0;   // only the latter
  std::size_t cache_total = 0;  // how many there can be
};

struct EngineLimits {
  std::size_t running = 8;  // this many answers are written at the same time, and the others wait
  std::optional<std::size_t> cache_blocks = std::nullopt;  // usually as many as the computer has memory for
};

// Runs the model on a thread of its own. Other threads hand it work and get the results through queues,
// so nothing but the engine thread ever touches the model.
class Engine {
 public:
  // More answers than this can't wait at the same time.
  static constexpr std::size_t most_waiting = 32;

  explicit Engine(EngineLimits limits = {});
  ~Engine();
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Lets go of the model in use, then loads this one. Returns right away, and `status` tells how it goes.
  // The answers that are being written are finished first.
  void load(std::string name, std::filesystem::path folder);

  // Lets go of the model in use and frees its memory, in the same way.
  void unload();

  // Returns right away. Several answers are written at the same time, and this one joins them as soon as there is
  // room. It fails if the
  // model in use is another one by then. Returns null if too many are waiting already. If the conversation is
  // too long for the model, it is refused, or loses its oldest messages if `drop_oldest_messages` is set.
  std::shared_ptr<Answer> ask(std::string model, std::vector<ChatMessage> messages, GenerationOptions options,
                              bool drop_oldest_messages = false);

  // Ends an answer before the engine's next step and frees its memory. If it is still waiting, it gives up
  // its place. Can be called at any time, and more than once.
  void cancel(Answer& answer);

  // Ends all answers and refuses new work. Returns when the engine thread is done.
  void stop();

  EngineStatus status() const;

  // Which answer each block of the cache belongs to.
  std::vector<CacheSlot> cache_map() const;

  // What the engine did lately.
  const StepLog& steps() const { return steps_; }

 private:
  using Clock = std::chrono::steady_clock;

  struct Question {
    std::string model;
    std::vector<ChatMessage> messages;
    GenerationOptions options;
    bool drop_oldest_messages;
    std::shared_ptr<Answer> answer;
    Clock::time_point asked = Clock::now();
  };
  // An answer that the engine is working on.
  struct Active {
    std::shared_ptr<Answer> answer;
    std::unique_ptr<Generation> generation;
    double waited;  // seconds, before it started
  };
  struct NextModel {
    std::string name;  // empty for none
    std::filesystem::path folder;
  };

  void change_model(EngineStatus::State state, NextModel next);
  void run();
  std::string try_to_load(const std::filesystem::path& folder);
  void start(Question question);
  void step();
  void run_step();
  void finish_step(Active& active, std::span<const float> scores, Step& step);
  static GenerationStatistics statistics_of(const Active& active);  // counts the time it waited too
  void pause_newest();
  void end_all(const std::string& problem);

  // Every thread can use these, but only while it holds the lock.
  mutable std::mutex mutex_;
  std::condition_variable work_arrived_;
  std::deque<Question> waiting_;
  std::optional<NextModel> next_model_;
  EngineStatus status_;
  std::shared_ptr<CachePool> pool_;  // the engine thread uses it without the lock, but only replaces it with it

  StepLog steps_;
  std::atomic<bool> stopping_ = false;
  // These are only for the engine thread.
  const EngineLimits limits_;
  std::unique_ptr<LoadedModel> loaded_;
  std::uint32_t answers_ = 0;  // so far
  std::vector<Active> running_;  // oldest first
  std::deque<Active> paused_;    // until there is enough memory again. They are all younger than the running ones
  std::thread thread_;                   // last, because it uses everything above
};

}  // namespace homefire
