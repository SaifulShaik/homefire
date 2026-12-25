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
  std::size_t running = 0;  // answers that are being written
  std::size_t waiting = 0;  // answers that wait for their turn
};

// Runs the model on a thread of its own. Other threads hand it work and get the results through queues,
// so nothing but the engine thread ever touches the model.
class Engine {
 public:
  // More answers than this can't wait at the same time.
  static constexpr std::size_t most_waiting = 32;

  Engine();
  ~Engine();
  Engine(const Engine&) = delete;
  Engine& operator=(const Engine&) = delete;

  // Lets go of the model in use, then loads this one. Returns right away, and `status` tells how it goes.
  // An answer that is being written is finished first.
  void load(std::string name, std::filesystem::path folder);

  // Lets go of the model in use and frees its memory, in the same way.
  void unload();

  // Returns right away. The answer is written as soon as the ones before it are done, and it fails if the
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
  struct NextModel {
    std::string name;  // empty for none
    std::filesystem::path folder;
  };

  void change_model(EngineStatus::State state, NextModel next);
  void run();
  std::string try_to_load(const std::filesystem::path& folder);
  void try_to_write(Question& question);
  void write(Question& question);

  // Every thread can use these, but only while it holds the lock.
  mutable std::mutex mutex_;
  std::condition_variable work_arrived_;
  std::deque<Question> waiting_;
  std::optional<NextModel> next_model_;
  EngineStatus status_;

  StepLog steps_;
  std::atomic<bool> stopping_ = false;
  std::unique_ptr<LoadedModel> loaded_;  // only for the engine thread
  std::thread thread_;                   // last, because it uses everything above
};

}  // namespace homefire
