#pragma once

#include <cstdint>

namespace magicstar {

// Owned by exactly one authenticated IngressRecord and used only under the
// ingress mutex. No position here can grant write authority. The transport
// send is void: once a visual replacement might have been submitted, only a completely
// reviewed replacement snapshot may continue in this same read-only view.
class P120ReadOnlyTerrainSession {
public:
    void arm() noexcept { mEnabled = true; }
    [[nodiscard]] bool enabled() const noexcept { return mEnabled; }
    [[nodiscard]] bool needsFullSnapshot() const noexcept { return mPossibleAir; }
    [[nodiscard]] bool hasPendingOrPossibleAir() const noexcept { return mInFlight || mPossibleAir; }

    [[nodiscard]] bool acceptsIngress(std::uint32_t primaryHeader) const noexcept {
        if (!mEnabled || mWithheld) return false;
        switch (primaryHeader) {
        case 4: case 8: case 69: case 113: case 129: case 144: case 175:
            // These IDs still require their existing exact shape, native
            // authentication and phase. #144 must remain pure movement.
            return true;
        default:
            // No block/entity actions, item use, writes, chat or commands.
            // Composed subclient headers also do not equal this allowlist.
            return false;
        }
    }

    [[nodiscard]] bool beginTerrain(std::uint32_t packetId, bool includesRadiusNotice = false,
                                    bool withholdRepeatedSubChunks = false) noexcept {
        if (!mEnabled || mWithheld) return false;
        const bool isSnapshot = packetId == 58U || packetId == 174U;
        const bool knownControl = packetId == 21U || packetId == 121U || (includesRadiusNotice && packetId == 70U);
        // A submitted plant/air display may not have reached the client.
        // With plant previews enabled, never trust a #174 refresh of that view.
        if (mInFlight || (withholdRepeatedSubChunks && mPossibleAir && packetId == 174U) ||
            (!isSnapshot && (mPossibleAir || !knownControl))) {
            withhold(); // Deltas, publisher/unload and 649 radius changes cannot follow an air snapshot.
            return false;
        }
        mInFlight = true;
        return true;
    }

    [[nodiscard]] bool beforeSubmit(bool replacedLeafSlot) noexcept {
        if (!mInFlight || mWithheld) return false;
        mPossibleAir |= replacedLeafSlot; // Conservative, before invoking the native sender.
        return true;
    }

    [[nodiscard]] bool completeSubmission() noexcept {
        if (!mInFlight || mWithheld) return false;
        mInFlight = false;
        return true;
    }

    void withhold() noexcept { mWithheld = true; }

private:
    bool mEnabled = false;
    bool mPossibleAir = false;
    bool mInFlight = false;
    bool mWithheld = false;
};

} // namespace magicstar
