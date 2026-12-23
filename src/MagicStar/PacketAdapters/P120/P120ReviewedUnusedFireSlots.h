#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/Common/NetworkSubChunkView.h"
#include "MagicStar/PacketAdapters/P120/P120UnsupportedTerrainAir.h"

namespace magicstar::packet_adapters::detail {

// Native 26.60.6 fire, typed age Int / west Byte: 0/0, 0/1, 1/1,
// other five directional fields fixed. These are not visual fallbacks.
[[nodiscard]] constexpr unsigned P120ReviewedUnusedFireBit(std::uint32_t source) {
    switch (source) {
    case 0xef75e5ddU: return 1U;
    case 0xb08f3292U: return 2U;
    case 0x70fba7b1U: return 4U;
    default: return 0U;
    }
}

using P120FireCarrierOrdinaryProject = std::optional<std::uint32_t> (*)(std::uint32_t);

// Witness the exact normal writer invocation. The core's reference count
// walks all 4,096 native indices before allowing any unused repair. The
// private converted string may be published only if *all* missing slots
// are the three reviewed nonzero, unreachable entries. No shape or slot
// is compacted; the core borrows an already mapped referenced target.
class P120UnusedFireSlotEvidence {
public:
    void observe(std::uint32_t source, std::optional<std::uint32_t> target) {
        const auto bit = P120ReviewedUnusedFireBit(source);
        if (bit && ((mObserved & bit) || mCount == 0 || target)) mBadFire = true;
        mObserved |= bit;
        if (mCount < mSlots.size()) mSlots[mCount] = {source, target};
        ++mCount;
    }

    [[nodiscard]] bool mentionsFire() const { return mObserved != 0; }

    template<class Ordinary>
    [[nodiscard]] bool verifies(const NetworkSubChunkView& storage,
                                const NetworkSubChunkRewriteDiagnostics& proof,
                                std::uint32_t protocol, bool hashes, Ordinary ordinary) const {
        if (mBadFire || mObserved != 7U || mCount != mSlots.size() ||
            storage.layerCount() != 1 || storage.bitsPerBlock(0) != 4U ||
            proof.layerIndex != 0 || proof.paletteSize != mSlots.size() ||
            proof.failure != NetworkSubChunkRewriteFailure::None || proof.failedSlots != 3 ||
            proof.referencedFailedSlots != 0 || proof.repairedUnusedSlots != 3) return false;
        const auto oldAir = GetP120ReviewedAirNetworkId(protocol, hashes);
        if (!oldAir) return false;
        bool hasAir = false;
        for (const auto& entry : mSlots) {
            if (P120ReviewedUnusedFireBit(entry.source)) continue;
            // No display-only substitute may enter the fire carrier. Even an
            // unused lichen (or other known slot) takes its normal exact ID.
            if (!entry.target || ordinary(entry.source) != entry.target) return false;
            if (entry.source == 0xdbf44120U && entry.target == oldAir) hasAir = true;
        }
        return hasAir;
    }

private:
    struct Slot {
        std::uint32_t source = 0;
        std::optional<std::uint32_t> target;
    };
    std::array<Slot, 14> mSlots{};
    std::size_t mCount = 0;
    unsigned mObserved = 0;
    bool mBadFire = false;
};

} // namespace magicstar::packet_adapters::detail
