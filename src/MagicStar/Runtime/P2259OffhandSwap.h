#pragma once

#include <cstdint>
#include <optional>

namespace ll::mod {
class NativeMod;
}

namespace magicstar {

namespace native {
void checkP2259OffhandExchange(ll::mod::NativeMod&) noexcept;
bool offhandTrialEnabled() noexcept;
}

// Owned by one ingress generation. An action cannot outlive the input that carried it.
class P2259OffhandSwap {
public:
    struct Hands {
        std::uint64_t runtimeId;
        int hotbarSlot;
        int shieldStackId;
        bool inOffhand;
        bool operator==(Hands const&) const = default;
    };

    void observe(std::uint64_t clientTick, std::uint64_t serverTick, std::optional<Hands> hands) noexcept {
        mPending.reset();
        if (!serverTick || clientTick <= mLatestInput) return;
        mLatestInput = clientTick;
        if (hands && serverTick > mLastClaim) mPending = Pending{serverTick, *hands};
    }

    [[nodiscard]] std::optional<Hands> claim(std::uint64_t serverTick) noexcept {
        const auto pending = mPending;
        mPending.reset();
        if (!pending || serverTick < pending->tick || serverTick - pending->tick > 1) return std::nullopt;
        mLastClaim = serverTick;
        return pending->hands;
    }

    void submitted(Hands const& hands) noexcept { mRefreshPlayer = hands.runtimeId; }

    [[nodiscard]] std::optional<std::uint64_t> takeRefresh(std::uint64_t serverTick) noexcept {
        if (!mRefreshPlayer || serverTick <= mLastClaim) return std::nullopt;
        const auto player = mRefreshPlayer;
        mRefreshPlayer.reset();
        return player;
    }

private:
    struct Pending {
        std::uint64_t tick;
        Hands hands;
    };
    std::uint64_t mLatestInput{};
    std::uint64_t mLastClaim{};
    std::optional<Pending> mPending;
    std::optional<std::uint64_t> mRefreshPlayer;
};

} // namespace magicstar
