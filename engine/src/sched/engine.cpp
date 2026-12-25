#include "sched/engine.h"

#include "core/error.h"

#include <algorithm>
#include <exception>
#include <format>
#include <new>
#include <utility>

namespace homefire {

using Update = Answer::Update;

Engine::Engine() : thread_([this] { run(); }) {}

Engine::~Engine() { stop(); }

EngineStatus Engine::status() const {
  const std::lock_guard lock(mutex_);
  EngineStatus status = status_;
  status.waiting = waiting_.size();
  return status;
}

void Engine::load(std::string name, std::filesystem::path folder) {
  change_model(EngineStatus::State::loading, {std::move(name), std::move(folder)});
}

void Engine::unload() { change_model(EngineStatus::State::no_model, {}); }

void Engine::change_model(EngineStatus::State state, NextModel next) {
  {
    // The status changes right away, so that nobody asks the old model any more.
    const std::lock_guard lock(mutex_);
    status_.state = state;
    status_.model = next.name;
    status_.problem.clear();
    next_model_ = std::move(next);
  }
  work_arrived_.notify_one();
}

std::shared_ptr<Answer> Engine::ask(std::string model, std::vector<ChatMessage> messages, GenerationOptions options,
                                    bool drop_oldest_messages) {
  auto answer = std::make_shared<Answer>();
  {
    const std::lock_guard lock(mutex_);
    if (waiting_.size() >= most_waiting) return nullptr;
    if (stopping_) {
      answer->updates_.push({Update::Kind::failed, "Homefire is shutting down."});
      return answer;
    }
    waiting_.push_back({std::move(model), std::move(messages), std::move(options), drop_oldest_messages, answer});
  }
  work_arrived_.notify_one();
  return answer;
}

void Engine::cancel(Answer& answer) {
  const std::lock_guard lock(mutex_);
  answer.cancelled_ = true;
  std::erase_if(waiting_, [&](const Question& question) { return question.answer.get() == &answer; });
}

void Engine::stop() {
  {
    const std::lock_guard lock(mutex_);
    stopping_ = true;
    for (const Question& question : waiting_) {
      question.answer->updates_.push({Update::Kind::failed, "Homefire is shutting down."});
    }
    waiting_.clear();
  }
  work_arrived_.notify_one();
  if (thread_.joinable()) thread_.join();
}

void Engine::run() {
  std::unique_lock lock(mutex_);
  while (true) {
    work_arrived_.wait(lock, [&] { return stopping_ || next_model_ || !waiting_.empty(); });
    if (stopping_) return;

    // The lock is only held between two pieces of work, so nobody ever has to wait for the model.
    if (next_model_) {
      const NextModel next = *std::exchange(next_model_, std::nullopt);
      lock.unlock();
      loaded_.reset();  // first, because there may not be enough memory for two
      const std::string problem = next.name.empty() ? "" : try_to_load(next.folder);
      lock.lock();
      // Somebody may have picked yet another model in the meantime. Then the status is about that one.
      if (!next_model_ && !next.name.empty()) {
        status_.state = problem.empty() ? EngineStatus::State::ready : EngineStatus::State::failed;
        status_.problem = problem;
      }
    } else {
      Question question = std::move(waiting_.front());
      waiting_.pop_front();
      const bool right_model = status_.state == EngineStatus::State::ready && question.model == status_.model;
      status_.running = 1;
      lock.unlock();
      if (right_model) {
        try_to_write(question);
      } else {
        question.answer->updates_.push({Update::Kind::failed, "This model isn't loaded any more."});
      }
      lock.lock();
      status_.running = 0;
    }
  }
}

// Returns what went wrong, or nothing if the model is ready.
std::string Engine::try_to_load(const std::filesystem::path& folder) {
  try {
    loaded_ = std::make_unique<LoadedModel>(folder);
    return "";
  } catch (const Error& error) {
    return error.what();
  } catch (const std::bad_alloc&) {
    return "There isn't enough memory for this model.";
  } catch (const std::exception& error) {
    return std::format("Something unexpected went wrong: {}", error.what());
  }
}

void Engine::try_to_write(Question& question) {
  std::string problem;
  try {
    write(question);
    return;
  } catch (const Error& error) {
    problem = error.what();
  } catch (const std::bad_alloc&) {
    problem = "There isn't enough memory left to continue.";
  } catch (const std::exception& error) {
    problem = std::format("Something unexpected went wrong: {}", error.what());
  }
  question.answer->updates_.push({Update::Kind::failed, problem});
}

void Engine::write(Question& question) {
  Queue<Update>& updates = question.answer->updates_;
  std::optional<Generation> generation;
  std::size_t dropped = 0;
  try {
    if (question.drop_oldest_messages) {
      // An answer needs room too. But a very high limit for it shouldn't cost the whole conversation.
      const auto longest = static_cast<std::size_t>(loaded_->model.config.max_positions);
      const std::size_t for_the_answer = std::min(question.options.max_tokens, longest / 4);
      dropped = drop_oldest(loaded_->tokenizer, question.messages, longest - for_the_answer);
    }
    question.options.stop_tokens = end_of_answer(loaded_->tokenizer);
    generation.emplace(*loaded_, chat_prompt(loaded_->tokenizer, question.messages), std::move(question.options));
  } catch (const TooLongError& error) {
    updates.push({Update::Kind::too_long, error.what()});
    return;
  } catch (const Error& error) {
    updates.push({Update::Kind::refused, error.what()});
    return;
  }
  updates.push({.kind = Update::Kind::started, .dropped_messages = dropped});
  const auto seconds = [](Clock::duration time) { return std::chrono::duration<double>(time).count(); };
  const double waited = seconds(Clock::now() - question.asked);
  while (generation->finish_reason() == FinishReason::none) {
    if (question.answer->cancelled_) return;
    if (stopping_) {
      updates.push({Update::Kind::failed, "Homefire is shutting down."});
      return;
    }
    Step step;
    const std::size_t read_before = generation->tokens_read();
    const std::size_t written_before = generation->tokens().size();
    step.start = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
    const auto start = Clock::now();
    std::string text = generation->step();
    step.seconds = seconds(Clock::now() - start);
    if (!text.empty()) updates.push({Update::Kind::text, std::move(text)});

    step.read = generation->tokens_read() - read_before;
    step.written = generation->tokens().size() - written_before;
    if (written_before == 0 && step.written > 0) {
      step.first_token_seconds = waited + generation->statistics().seconds_to_first_token;
    }
    const EngineStatus now = status();
    step.running = now.running;
    step.waiting = now.waiting;
    steps_.add(step);
  }
  GenerationStatistics statistics = generation->statistics();
  if (statistics.answer_tokens > 0) statistics.seconds_to_first_token += waited;
  updates.push({Update::Kind::finished, "", generation->finish_reason(), statistics});
}

}  // namespace homefire
