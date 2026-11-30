#pragma once

#include <string_view>

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool P121NeedsInitialLoadingEnd(int protocol) noexcept {
    return protocol == 685 || protocol == 686;
}

inline constexpr std::string_view kP2225InitialLoadingEndFrame{"\xb8\x02\x04\x00", 4};
inline constexpr auto kP2225InitialLoadingEndBody = kP2225InitialLoadingEndFrame.substr(2);

// Both legacy confirmations must belong to the same announced player on this connection.
class P121InitialLoading {
public:
    void confirmInitialization() noexcept { mInitialized = true; }
    void confirmRespawn() noexcept { mRespawnConfirmed = true; }
    [[nodiscard]] bool pendingEnd() const noexcept {
        return mInitialized && mRespawnConfirmed && !mEndDelivered;
    }
    void finish() noexcept { mEndDelivered = true; }

private:
    bool mInitialized = false;
    bool mRespawnConfirmed = false;
    bool mEndDelivered = false;
};

} // namespace magicstar::packet_adapters
