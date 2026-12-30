#pragma once

#include "core/config.h"
#include "core/pages.h"
#include "tokenizer/tokenizer.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace homefire {

// The cache is handed out in blocks with room for this many tokens.
constexpr std::size_t cache_block = 16;

// The keys and values of a few neighbouring tokens, for all layers.
struct CacheBlock {
  std::uint64_t id;  // no two blocks ever have the same
  std::size_t slot;  // its place on the map of the cache
  PageVector<float> numbers;
  std::shared_ptr<void> for_graphics_chip = nullptr;  // how that chip knows these numbers, once it has used them
};

// A place on the map of the cache, for the dashboard.
struct CacheSlot {
  std::size_t slot;
  std::uint32_t owner;  // the number of the answer that used it last
  bool kept;            // the answer is over, and the block only stays for later
};

// All of the cache's memory. Conversations take blocks out of it as they grow. Blocks that nobody uses any more can
// stay for a while, in case a later text begins with the same tokens. Then these don't have to be read again.
//
// Only one thread may use a pool, but every thread can ask for the numbers of blocks.
class CachePool {
 public:
  static constexpr std::size_t no_limit = std::numeric_limits<std::size_t>::max();

  // At most `capacity` blocks exist at the same time. At most `most_kept` stay after their conversation is over.
  explicit CachePool(const ModelConfig& config, std::size_t capacity = no_limit, std::size_t most_kept = 0);

  // How many bytes one block takes up.
  static std::uint64_t block_size(const ModelConfig& config);

  // An empty block, or null if there is no memory left. It is free again as soon as nobody holds it.
  std::shared_ptr<CacheBlock> take();

  // The blocks of the longest known text that these tokens begin with.
  std::vector<std::shared_ptr<CacheBlock>> find(std::span<const TokenId> tokens);

  // Keeps full blocks for later. `tokens` is what they hold, from the start of the text on.
  void keep(std::span<const TokenId> tokens, std::span<const std::shared_ptr<CacheBlock>> blocks);

  std::size_t capacity() const { return capacity_; }
  std::size_t used() const { return books_->used; }  // by conversations, and kept for later
  std::size_t kept() const { return kept_count_; }
  // All blocks that exist right now. Only for pools with a limit.
  std::vector<CacheSlot> map() const;
  void mark(const std::shared_ptr<CacheBlock>& block, std::uint32_t owner, bool kept);

  // How many could be taken right now.
  std::size_t available() const;

  std::size_t numbers_in_layer() const { return numbers_in_layer_; }
  std::size_t width() const { return width_; }

 private:
  using Tokens = std::array<TokenId, cache_block>;
  // A block only fits if everything before it was the same too. So the block before it is part of its name.
  using Name = std::pair<std::uint64_t, Tokens>;
  struct Kept {
    std::shared_ptr<CacheBlock> block;
    std::uint64_t last_use;
  };

  bool forget_oldest(bool only_unused);

  std::size_t width_;             // of one key or value
  std::size_t numbers_in_layer_;  // keys and values
  std::size_t layers_;
  std::size_t capacity_;
  std::size_t most_kept_;
  std::uint64_t next_id_ = 1;
  std::uint64_t next_use_ = 0;
  std::map<Name, Kept> kept_;
  std::atomic<std::size_t> kept_count_ = 0;
  // Shared with the blocks, because the last one may be let go after the pool is gone.
  struct Books {
    std::atomic<std::size_t> used = 0;
    std::vector<std::size_t> free_slots;
    std::vector<std::atomic<std::uint64_t>> marks;  // for each slot: 0 if it is free, or 2 * owner + kept + 1
  };
  std::shared_ptr<Books> books_ = std::make_shared<Books>();
};

// Remembers the keys and values of every token of one text. Without it, each new token would mean running the
// whole text through the model again.
class KeyValueCache {
 public:
  // With a pool of its own that has no limit.
  explicit KeyValueCache(const ModelConfig& config) : KeyValueCache(std::make_shared<CachePool>(config)) {}
  // `owner` is the number that the map of the cache shows for its blocks.
  explicit KeyValueCache(std::shared_ptr<CachePool> pool, std::uint32_t owner = 0) : pool_(std::move(pool)), owner_(owner) {}

  // How many tokens it holds.
  std::size_t length() const { return length_; }

  // Makes sure that this many more tokens fit. Returns false if the memory runs out.
  bool make_room(std::size_t tokens);
  void grow(std::size_t tokens) { length_ += tokens; }  // after they were written into the room

  // Starts with what is known about the beginning of this text. Only for an empty cache. The last token is
  // always left to do, because its result says what comes next.
  void reuse(std::span<const TokenId> text);

  // Lets go of all blocks. The pool may keep them for a while. `text` is what the cache holds.
  void clear(std::span<const TokenId> text);

  // Where the keys and values of a block of tokens begin in a layer. Each token has one row.
  float* keys(std::size_t layer, std::size_t block) { return &blocks_[block]->numbers[layer * pool_->numbers_in_layer()]; }
  float* values(std::size_t layer, std::size_t block) { return keys(layer, block) + pool_->width() * cache_block; }
  std::size_t width() const { return pool_->width(); }
  std::size_t numbers_in_layer() const { return pool_->numbers_in_layer(); }
  std::span<const std::shared_ptr<CacheBlock>> blocks() const { return blocks_; }

 private:
  std::shared_ptr<CachePool> pool_;
  std::uint32_t owner_;
  std::vector<std::shared_ptr<CacheBlock>> blocks_;
  std::size_t length_ = 0;
};

}  // namespace homefire
