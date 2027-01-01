#pragma once
// Thread-safe LRU cache with an explicit byte limit and generation-based
// invalidation. invalidate_all() bumps the generation; entries from an older
// generation are never returned and are evicted on touch or by pressure.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>

namespace mtb::kernel {

struct CacheStats {
  std::uint64_t hits = 0, misses = 0, evictions = 0, stale = 0, too_large = 0;
  std::size_t bytes = 0, entries = 0, limit = 0;
};

template <class K, class V, class Hash = std::hash<K>> class BoundedCache {
public:
  using SizeFn = std::function<std::size_t(const K &, const V &)>;
  BoundedCache(std::size_t byte_limit, SizeFn size) : limit_(byte_limit), size_(std::move(size)) {}

  std::optional<V> get(const K &k) {
    std::lock_guard l(m_);
    auto it = map_.find(k);
    if (it == map_.end()) { ++s_.misses; return std::nullopt; }
    if (it->second->gen != gen_) { ++s_.stale; ++s_.misses; erase(it); return std::nullopt; }
    lru_.splice(lru_.begin(), lru_, it->second);
    ++s_.hits;
    return it->second->value;
  }

  // Returns false when the entry alone exceeds the limit (not stored).
  bool put(const K &k, V v) {
    const std::size_t b = size_(k, v);
    std::lock_guard l(m_);
    if (b > limit_) { ++s_.too_large; return false; }
    if (auto it = map_.find(k); it != map_.end()) erase(it);
    while (!lru_.empty() && bytes_ + b > limit_) { erase(map_.find(lru_.back().key)); ++s_.evictions; }
    lru_.push_front(Entry{k, std::move(v), b, gen_});
    try { map_.emplace(k, lru_.begin()); }
    catch (...) { lru_.pop_front(); throw; } // keep list and map in step
    bytes_ += b;
    return true;
  }

  void invalidate_all() { std::lock_guard l(m_); ++gen_; }
  void clear() { std::lock_guard l(m_); lru_.clear(); map_.clear(); bytes_ = 0; }
  CacheStats stats() const {
    std::lock_guard l(m_);
    CacheStats c = s_; c.bytes = bytes_; c.entries = map_.size(); c.limit = limit_;
    return c;
  }

private:
  struct Entry { K key; V value; std::size_t bytes; std::uint64_t gen; };
  using It = typename std::list<Entry>::iterator;
  void erase(typename std::unordered_map<K, It, Hash>::iterator it) {
    bytes_ -= it->second->bytes;
    lru_.erase(it->second);
    map_.erase(it);
  }
  std::size_t limit_;
  SizeFn size_;
  mutable std::mutex m_;
  std::list<Entry> lru_;
  std::unordered_map<K, It, Hash> map_;
  std::size_t bytes_ = 0;
  std::uint64_t gen_ = 0;
  CacheStats s_;
};

} // namespace mtb::kernel
