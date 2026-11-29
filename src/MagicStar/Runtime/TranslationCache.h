#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>

namespace magicstar::packet_adapters {
class P975RecipeCatalog;
class P944ItemBinding;
class P975ItemBinding;
} // namespace magicstar::packet_adapters

namespace magicstar {

class TranslationCache {
public:
  struct Value {
    std::shared_ptr<const std::string> body;
    std::variant<std::monostate, std::shared_ptr<const packet_adapters::P975RecipeCatalog>,
                 std::shared_ptr<const packet_adapters::P944ItemBinding>,
                 std::shared_ptr<const packet_adapters::P975ItemBinding>>
        metadata;
  };

  explicit TranslationCache(std::size_t budgetBytes) : shardBudget_(budgetBytes / kShardCount) {}

  [[nodiscard]] std::optional<Value> find(int protocol, std::uint32_t packetId, std::string_view source) const noexcept {
    if (shardBudget_ < kEntryOverhead) {
      return std::nullopt;
    }
    const auto key = fingerprint(protocol, packetId, source);
    const auto& shard = shards_[key % kShardCount];
    try {
      std::shared_lock lock(shard.mutex);
      if (shard.entries) {
        const auto entry = shard.entries->byKey.find(key);
        if (entry != shard.entries->byKey.end() && entry->second.protocol == protocol &&
            entry->second.packetId == packetId && entry->second.source == source) {
          return entry->second.value;
        }
      }
    } catch (...) {
      // A cache failure leaves the original conversion path available.
    }
    return std::nullopt;
  }

  void remember(int protocol, std::uint32_t packetId, std::string_view source, Value value,
                std::size_t metadataBytes = 0) noexcept {
    if (!value.body || shardBudget_ < kEntryOverhead || metadataBytes > shardBudget_ - kEntryOverhead) {
      return;
    }
    const auto availableBytes = shardBudget_ - kEntryOverhead - metadataBytes;
    const auto bodyBytes = value.body->capacity();
    if (bodyBytes > availableBytes || source.size() > availableBytes - bodyBytes) {
      return;
    }

    try {
      const auto key = fingerprint(protocol, packetId, source);
      std::string sourceCopy(source);
      if (sourceCopy.capacity() > availableBytes - bodyBytes) {
        return;
      }
      const auto charge = kEntryOverhead + metadataBytes + bodyBytes + sourceCopy.capacity();
      auto& shard = shards_[key % kShardCount];
      std::unique_lock lock(shard.mutex);
      if (!shard.entries) {
        shard.entries = std::make_unique<Entries>();
      }
      auto& entries = *shard.entries;
      // An equal fingerprint can only save work after a full match in find().
      if (entries.byKey.contains(key)) {
        return;
      }
      while (entries.bytes > shardBudget_ - charge || entries.fifo.size() == kEntriesPerShard) {
        const auto oldest = entries.byKey.find(entries.fifo.front());
        entries.bytes -= oldest->second.charge;
        entries.byKey.erase(oldest);
        entries.fifo.pop_front();
      }
      entries.fifo.push_back(key);
      try {
        entries.byKey.emplace(key, Entry{protocol, packetId, std::move(sourceCopy), std::move(value), charge});
      } catch (...) {
        entries.fifo.pop_back();
        return;
      }
      entries.bytes += charge;
    } catch (...) {
      // Allocation failure may reduce hit rate. It cannot prevent the packet from being sent.
    }
  }

  [[nodiscard]] std::size_t sizeBytes() const {
    std::size_t bytes = 0;
    for (const auto& shard : shards_) {
      std::shared_lock lock(shard.mutex);
      if (shard.entries) {
        bytes += shard.entries->bytes;
      }
    }
    return bytes;
  }

  [[nodiscard]] std::size_t entryCount() const {
    std::size_t count = 0;
    for (const auto& shard : shards_) {
      std::shared_lock lock(shard.mutex);
      if (shard.entries) {
        count += shard.entries->byKey.size();
      }
    }
    return count;
  }

private:
  static constexpr std::size_t kShardCount = 8;
  static constexpr std::size_t kEntriesPerShard = 256;
  // Allow for entry bookkeeping, object allocations and the index's retained capacity.
  static constexpr std::size_t kEntryOverhead = 320;

  struct Entry {
    int protocol;
    std::uint32_t packetId;
    std::string source;
    Value value;
    std::size_t charge;
  };

  struct Entries {
    std::unordered_map<std::uint64_t, Entry> byKey;
    std::deque<std::uint64_t> fifo;
    std::size_t bytes = 0;
  };

  struct Shard {
    mutable std::shared_mutex mutex;
    std::unique_ptr<Entries> entries;
  };

  [[nodiscard]] static std::uint64_t mix(std::uint64_t word) noexcept {
    word ^= word >> 30;
    word *= 0xbf58476d1ce4e5b9ULL;
    word ^= word >> 27;
    word *= 0x94d049bb133111ebULL;
    return word ^ (word >> 31);
  }

  [[nodiscard]] static std::uint64_t fingerprint(int protocol, std::uint32_t packetId,
                                                 std::string_view source) noexcept {
    const auto identity = (static_cast<std::uint64_t>(static_cast<std::uint32_t>(protocol)) << 32) | packetId;
    auto hash = mix(identity ^ source.size());
    constexpr std::size_t wordBytes = sizeof(std::uint64_t);
    if (source.size() <= wordBytes) {
      std::uint64_t word = 0;
      if (!source.empty()) {
        std::memcpy(&word, source.data(), source.size());
      }
      return mix(hash ^ word);
    }
    const auto last = source.size() - wordBytes;
    for (const auto offset : {std::size_t{0}, last / 4, last / 2, last - last / 4, last}) {
      std::uint64_t word;
      std::memcpy(&word, source.data() + offset, wordBytes);
      hash = mix(hash ^ word);
    }
    return hash;
  }

  const std::size_t shardBudget_;
  std::array<Shard, kShardCount> shards_{};
};

// One conversion attempt. The borrowed source must outlive lookup/publication.
struct TranslationCacheAccess {
    using Body = std::shared_ptr<const std::string>;

    template <typename Metadata = std::monostate>
    [[nodiscard]] Body find(Metadata* metadata = nullptr) const noexcept {
        if (!cache) return {};
        auto hit = cache->find(protocol, packetId, source);
        if (!hit) return {};
        const auto* matched = std::get_if<Metadata>(&hit->metadata);
        if (!matched) return {};
        if (metadata) *metadata = *matched;
        return std::move(hit->body);
    }

    template <typename Metadata = std::monostate>
    [[nodiscard]] Body remember(std::string& translated, Metadata metadata = {}, std::size_t metadataBytes = 0) const noexcept {
        if (!cache) return {};
        try {
            auto body = std::make_shared<const std::string>(std::move(translated));
            cache->remember(protocol, packetId, source, {body, std::move(metadata)}, metadataBytes);
            return body;
        } catch (...) {
            // Allocation precedes the string move; the caller still owns the result.
            return {};
        }
    }

    TranslationCache* cache;
    int protocol;
    std::uint32_t packetId;
    std::string_view source;
};

} // namespace magicstar
