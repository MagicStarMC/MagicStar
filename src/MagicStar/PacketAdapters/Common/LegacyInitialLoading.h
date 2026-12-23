#pragma once

#include "MagicStar/Runtime/P120Protocol.h"

#include <string_view>

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool NeedsLegacyInitialLoadingEnd(int protocol) noexcept {
    return P120ReadinessBit(protocol) || protocol == 685 || protocol == 686;
}

inline constexpr std::string_view kP2225InitialLoadingEndFrame{"\xb8\x02\x04\x00", 4};
inline constexpr auto kP2225InitialLoadingEndBody = kP2225InitialLoadingEndFrame.substr(2);

// Both legacy confirmations must belong to the same announced player on this connection.
class LegacyInitialLoading {
public:
    void confirmInitialization() noexcept { mInitialized = true; }
    void confirmRespawn() noexcept { mRespawnConfirmed = true; }
    [[nodiscard]] bool awaitingRespawn() const noexcept { return !mRespawnConfirmed && !mFinished; }
    [[nodiscard]] bool pendingEnd() const noexcept {
        return mInitialized && mRespawnConfirmed && !mFinished;
    }
    void finish() noexcept { mFinished = true; }
    // A client can initialize without #45. Its later death is not part of this join.
    void observeNativeInitialization() noexcept {
        if (mInitialized && !mRespawnConfirmed) finish();
    }

private:
    bool mInitialized = false;
    bool mRespawnConfirmed = false;
    bool mFinished = false;
};

} // namespace magicstar::packet_adapters
