#pragma once

#include "MagicStar/Runtime/TranslationCache.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/MinecraftPacketIds.h"

#include <array>
#include <atomic>
#include <optional>

class Packet;

namespace magicstar::native {

[[nodiscard]] bool verifyNativeSubChunkLookup() noexcept;
[[nodiscard]] TranslationCacheAccess::Body findNativeSubChunkTranslation(
    TranslationCache& cache, int protocol, const Packet& packet, BinaryStream& scratch) noexcept;

class LegacyPacketBodyStream {
public:
    LegacyPacketBodyStream(MinecraftPacketIds id, const TranslationCache* cache) {
        if (cache && id == MinecraftPacketIds::SubChunkPacket) {
            for (auto& slot : slots_) {
                if (slot.busy.test_and_set(std::memory_order_acquire)) continue;
                slot.bytes.clear();
                try {
                    stream_.emplace(slot.bytes);
                    slot_ = &slot;
                    return;
                } catch (...) {
                    slot.busy.clear(std::memory_order_release);
                    break;
                }
            }
        }
        stream_.emplace();
    }

    ~LegacyPacketBodyStream() {
        if (!slot_) return;
        stream_.reset();
        if (slot_->bytes.capacity() > kRetainedCapacity) std::string{}.swap(slot_->bytes);
        slot_->busy.clear(std::memory_order_release);
    }

    [[nodiscard]] BinaryStream& stream() { return *stream_; }

private:
    // Contending or reentrant writers can always fall back to an owned stream.
    static constexpr std::size_t kRetainedCapacity = 256 * 1024;
    struct Slot {
        std::atomic_flag busy{};
        std::string bytes;
    };
    static std::array<Slot, 4> slots_;
    Slot* slot_ = nullptr;
    std::optional<BinaryStream> stream_;
};

inline std::array<LegacyPacketBodyStream::Slot, 4> LegacyPacketBodyStream::slots_{};

[[nodiscard]] constexpr bool CacheLegacyNotification(MinecraftPacketIds id, bool hasItemBinding) {
    using Id = MinecraftPacketIds;
    return id == Id::SubChunkPacket || id == Id::FullChunkData || id == Id::AvailableCommands ||
           id == Id::BiomeDefinitionList || (id == Id::CreativeContent && hasItemBinding);
}

} // namespace magicstar::native
