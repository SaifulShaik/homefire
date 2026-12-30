#include "sched/engine.h"

#include "core/error.h"
#include "core/memory.h"
#include "model/forward.h"

#include <algorithm>
#include <exception>
#include <format>
#include <new>
#include <utility>

namespace homefire {

using Update = Answer::Update;

namespace {

double to_seconds(std::chrono::steady_clock::duration time) { return std::chrono::duration<double>(time).count(); }

std::size_t blocks_for(std::size_t tokens) { return (tokens + cache_block - 1) / cache_block; }

// The model and its cache together get three quarters of the computer's memory. An eighth may hold on to what earlier
// conversations left behind.
std::shared_ptr<CachePool> make_pool(const Model& model, const EngineLimits& limits) {
  const std::uint64_t computer = computer_memory(), block = CachePool::block_size(model.config);
  const std::uint64_t most = model.gpu ? std::min(computer / 4 * 3, gpu::memory_limit()) : computer / 4 * 3;
  const std::uint64_t room = most - std::min(most, model.size());
  const std::size_t most_useful = limits.running * blocks_for(static_cast<std::size_t>(model.config.max_positions));
  const std::size_t capacity = limits.cache_blocks.value_or(std::clamp<std::size_t>(room / block, 16, most_useful));
  return std::make_shared<CachePool>(model.config, capacity, std::min<std::size_t>(capacity, computer / 8 / block));
}

}  // namespace

Engine::Engine(EngineLimits limits) : limits_(limits), thread_([this] { run(); }) {}

Engine::~Engine() { stop(); }

EngineStatus Engine::status() const {
  const std::lock_guard lock(mutex_);
  EngineStatus status = status_;
  status.waiting += waiting_.size();  // on top of the paused ones
  if (pool_) {
    status.cache_used = pool_->used();
    status.cache_kept = pool_->kept();
    status.cache_total = pool_->capacity();
  }
  return status;
}

std::vector<CacheSlot> Engine::cache_map() const {
  std::shared_ptr<const CachePool> pool;
  {
    const std::lock_guard lock(mutex_);
    pool = pool_;
  }
  return pool ? pool->map() : std::vector<CacheSlot>();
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
    const auto is_busy = [&] { return !running_.empty() || !paused_.empty(); };
    status_.running = running_.size();
    status_.waiting = paused_.size();
    work_arrived_.wait(lock, [&] { return stopping_ || next_model_ || !waiting_.empty() || is_busy(); });
    if (stopping_) break;

    // The lock is only held between two pieces of work, so nobody ever has to wait for the model.
    if (next_model_ && !is_busy()) {
      const NextModel next = *std::exchange(next_model_, std::nullopt);
      pool_.reset();
      lock.unlock();
      loaded_.reset();  // first, because there may not be enough memory for two
      const std::string problem = next.name.empty() ? "" : try_to_load(next.folder);
      lock.lock();
      if (loaded_) pool_ = make_pool(loaded_->model, limits_);
      status_.gpu = loaded_ && loaded_->model.gpu ? gpu::device_name() : "";
      // Somebody may have picked yet another model in the meantime. Then the status is about that one.
      if (!next_model_ && !next.name.empty()) {
        status_.state = problem.empty() ? EngineStatus::State::ready : EngineStatus::State::failed;
        status_.problem = problem;
      }
      continue;
    }
    // Paused answers were there first, so nobody new starts before them.
    std::optional<Question> question;
    bool right_model = false;
    if (!next_model_ && paused_.empty() && !waiting_.empty() && running_.size() < limits_.running) {
      question = std::move(waiting_.front());
      waiting_.pop_front();
      right_model = status_.state == EngineStatus::State::ready && question->model == status_.model;
      ++status_.running;
    }
    lock.unlock();
    if (question && right_model) start(std::move(*question));
    else if (question) question->answer->updates_.push({Update::Kind::failed, "This model isn't loaded any more."});
    if (is_busy()) step();
    lock.lock();
  }
  lock.unlock();
  end_all("Homefire is shutting down.");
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

// Does something for an answer, and returns what went wrong, or nothing.
template <typename Work>
static std::string try_to(Work work) {
  try {
    work();
    return "";
  } catch (const Error& error) {
    return error.what();
  } catch (const std::bad_alloc&) {
    return "There isn't enough memory left to continue.";
  } catch (const std::exception& error) {
    return std::format("Something unexpected went wrong: {}", error.what());
  }
}

void Engine::start(Question question) {
  Queue<Update>& updates = question.answer->updates_;
  std::size_t dropped = 0;
  Active active{question.answer, nullptr, 0};
  Update::Kind kind = Update::Kind::refused;
  const std::string problem = try_to([&] {
    if (question.drop_oldest_messages) {
      // An answer needs room too. But a very high limit for it shouldn't cost the whole conversation.
      const std::size_t longest = longest_text(loaded_->model.config, pool_.get());
      const std::size_t for_the_answer = std::min(question.options.max_tokens, longest / 4);
      dropped = drop_oldest(loaded_->tokenizer, question.messages, longest - for_the_answer);
    }
    question.options.stop_tokens = end_of_answer(loaded_->tokenizer);
    try {
      active.generation = std::make_unique<Generation>(*loaded_, chat_prompt(loaded_->tokenizer, question.messages),
                                                       std::move(question.options), pool_, ++answers_);
    } catch (const TooLongError&) {
      kind = Update::Kind::too_long;
      throw;
    }
  });
  if (!problem.empty()) {
    updates.push({kind, problem});
    return;
  }
  updates.push({.kind = Update::Kind::started, .dropped_messages = dropped});
  active.waited = to_seconds(Clock::now() - question.asked);
  running_.push_back(std::move(active));
}

void Engine::step() {
  // If this goes wrong for one answer, only that one ends. If the model itself can't run, none can go on.
  if (const std::string problem = try_to([&] { run_step(); }); !problem.empty()) end_all(problem);
}

void Engine::end_all(const std::string& problem) {
  for (const Active& active : running_) active.answer->updates_.push({Update::Kind::failed, problem});
  for (const Active& active : paused_) active.answer->updates_.push({Update::Kind::failed, problem});
  running_.clear();
  paused_.clear();
}

void Engine::pause_newest() {
  running_.back().generation->pause();
  paused_.push_front(std::move(running_.back()));
  running_.pop_back();
}

// One trip through the model, for all answers together. Each token that is written needs all weights from the memory
// once, so it costs little more to write one for every answer on the same trip.
void Engine::run_step() {
  const auto cancelled = [](const Active& active) { return active.answer->cancelled_.load(); };
  std::erase_if(running_, cancelled);
  std::erase_if(paused_, cancelled);
  while (!paused_.empty() && running_.size() < limits_.running) {
    // Besides its own text, there should be room for everybody to grow. Otherwise it would be paused again at once.
    const std::size_t needed = blocks_for(paused_.front().generation->tokens_so_far() + 1) + running_.size();
    if (!running_.empty() && pool_->available() < needed) break;
    paused_.front().generation->resume();
    running_.push_back(std::move(paused_.front()));
    paused_.pop_front();
  }

  Step step;
  std::vector<TextPart> parts;
  std::vector<std::size_t> taking_part;
  std::size_t left_to_read = prompt_part;  // for all together, so that long questions don't hold up those who write
  for (std::size_t i = 0; i < running_.size(); ++i) {
    Generation& generation = *running_[i].generation;
    const bool writing = generation.is_writing();
    const auto next = generation.next(writing ? 1 : left_to_read);
    if (next.empty()) continue;
    while (i < running_.size() && !generation.cache().make_room(next.size())) pause_newest();
    if (i == running_.size()) break;
    parts.push_back({next, &generation.cache()});
    taking_part.push_back(i);
    if (!writing) {
      left_to_read -= next.size();
      step.read += next.size();
    }
  }
  if (parts.empty()) return;

  step.start = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
  const auto start = Clock::now();
  const cpu::Matrix rows = forward(loaded_->model, parts);
  // Only the last token of a text decides how it goes on.
  cpu::Matrix last_rows(0, rows.columns);
  std::vector<std::size_t> writers;
  std::size_t end = 0;
  for (std::size_t p = 0; p < parts.size(); ++p) {
    end += parts[p].tokens.size();
    if (!running_[taking_part[p]].generation->is_up_to_date()) continue;
    const auto row = rows.row(end - 1);
    last_rows.values.insert(last_rows.values.end(), row.begin(), row.end());
    ++last_rows.rows;
    writers.push_back(taking_part[p]);
  }
  std::vector<std::size_t> over;  // answers that end with this step
  std::vector<Update> news;       // what they will be told
  if (!writers.empty()) {
    const cpu::Matrix scores = score(loaded_->model, last_rows);
    for (std::size_t w = 0; w < writers.size(); ++w) {
      Active& active = running_[writers[w]];
      const std::string problem = try_to([&] { finish_step(active, scores.row(w), step); });
      const FinishReason reason = active.generation->finish_reason();
      if (!problem.empty()) news.push_back({Update::Kind::failed, problem});
      else if (reason != FinishReason::none) news.push_back({Update::Kind::finished, "", reason, statistics_of(active)});
      else continue;
      over.push_back(writers[w]);
    }
  }
  step.seconds = to_seconds(Clock::now() - start);
  const EngineStatus now = status();
  step.running = running_.size();
  step.waiting = now.waiting;
  steps_.add(std::move(step));
  // Only now, so that whoever hears of the end also finds this step in the log.
  for (std::size_t i = over.size(); i-- > 0;) {
    const auto active = running_.begin() + static_cast<std::ptrdiff_t>(over[i]);
    active->answer->updates_.push(std::move(news[i]));
    running_.erase(active);
  }
}

GenerationStatistics Engine::statistics_of(const Active& active) {
  GenerationStatistics statistics = active.generation->statistics();
  if (statistics.answer_tokens > 0) statistics.seconds_to_first_token += active.waited;
  return statistics;
}

// Writes the next token of an answer, now that the scores for it are there.
void Engine::finish_step(Active& active, std::span<const float> scores, Step& step) {
  Generation& generation = *active.generation;
  Queue<Update>& updates = active.answer->updates_;
  const std::size_t before = generation.tokens().size();
  std::string text = generation.write(scores);
  Update update{Update::Kind::text, std::move(text)};
  if (generation.written()) update.tokens.push_back(*generation.written());
  if (!update.text.empty() || !update.tokens.empty()) updates.push(std::move(update));
  step.written += generation.tokens().size() - before;
  if (before == 0 && !generation.tokens().empty()) {
    step.first_token_seconds.push_back(statistics_of(active).seconds_to_first_token);
  }
}

}  // namespace homefire
