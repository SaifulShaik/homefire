#include "kv/cache.h"

#include <algorithm>

namespace homefire {

CachePool::CachePool(const ModelConfig& config, std::size_t capacity, std::size_t most_kept)
    : width_(static_cast<std::size_t>(config.num_key_value_heads * config.head_size())),
      numbers_in_layer_(2 * width_ * cache_block),
      layers_(static_cast<std::size_t>(config.num_layers)),
      capacity_(capacity),
      most_kept_(most_kept) {}

std::uint64_t CachePool::block_size(const ModelConfig& config) {
  const CachePool pool(config);
  return pool.numbers_in_layer_ * pool.layers_ * sizeof(float);
}

std::shared_ptr<CacheBlock> CachePool::take() {
  while (used() >= capacity_) {
    if (!forget_oldest(true)) return nullptr;
  }
  auto block = std::make_unique<CacheBlock>(next_id_, std::vector<float>(numbers_in_layer_ * layers_));
  ++next_id_;
  ++*used_;
  return {block.release(), [used = used_](CacheBlock* over) {
            delete over;
            --*used;
          }};
}

std::vector<std::shared_ptr<CacheBlock>> CachePool::find(std::span<const TokenId> tokens) {
  std::vector<std::shared_ptr<CacheBlock>> found;
  Name name{0, {}};
  const std::uint64_t use = next_use_ += tokens.size() + 1;
  for (; tokens.size() >= cache_block; tokens = tokens.subspan(cache_block)) {
    std::ranges::copy(tokens.first(cache_block), name.second.begin());
    const auto kept = kept_.find(name);
    if (kept == kept_.end()) break;
    // Later blocks are useless without the earlier ones, so they count as a little older and go first.
    kept->second.last_use = use - found.size();
    name.first = kept->second.block->id;
    found.push_back(kept->second.block);
  }
  return found;
}

void CachePool::keep(std::span<const TokenId> tokens, std::span<const std::shared_ptr<CacheBlock>> blocks) {
  Name name{0, {}};
  const std::uint64_t use = next_use_ += tokens.size() + 1;
  for (std::size_t i = 0; i < std::min(tokens.size() / cache_block, blocks.size()); ++i) {
    std::ranges::copy(tokens.subspan(i * cache_block, cache_block), name.second.begin());
    // If the same text is there already, its block stays, and the new one is let go.
    Kept& kept = kept_.try_emplace(name, blocks[i], 0).first->second;
    kept.last_use = use - i;
    name.first = kept.block->id;
  }
  kept_count_ = kept_.size();
  while (kept_.size() > most_kept_) forget_oldest(false);
}

// Forgets the block that was used the longest time ago. If a conversation still uses it, that doesn't free any
// memory, and `only_unused` leaves such blocks alone. Returns false if there is none.
bool CachePool::forget_oldest(bool only_unused) {
  auto oldest = kept_.end();
  for (auto entry = kept_.begin(); entry != kept_.end(); ++entry) {
    if (only_unused && entry->second.block.use_count() > 1) continue;
    if (oldest == kept_.end() || entry->second.last_use < oldest->second.last_use) oldest = entry;
  }
  if (oldest == kept_.end()) return false;
  kept_.erase(oldest);
  kept_count_ = kept_.size();
  return true;
}

std::size_t CachePool::available() const {
  const auto only_kept = std::ranges::count_if(kept_, [](const auto& entry) { return entry.second.block.use_count() == 1; });
  return capacity_ - std::min(capacity_, used()) + static_cast<std::size_t>(only_kept);
}

bool KeyValueCache::make_room(std::size_t tokens) {
  while (blocks_.size() * cache_block < length_ + tokens) {
    auto block = pool_->take();
    if (!block) return false;
    blocks_.push_back(std::move(block));
  }
  return true;
}

void KeyValueCache::reuse(std::span<const TokenId> text) {
  blocks_ = pool_->find(text.first(text.empty() ? 0 : text.size() - 1));
  length_ = blocks_.size() * cache_block;
}

void KeyValueCache::clear(std::span<const TokenId> text) {
  pool_->keep(text.first(std::min(text.size(), length_)), blocks_);
  blocks_.clear();
  length_ = 0;
}

}  // namespace homefire
