#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/Runtime/MinecartIdentities.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace magicstar {

struct P2193DimensionChange {
    std::optional<std::uint32_t> loadingScreenId;
};

[[nodiscard]] inline std::optional<P2193DimensionChange>
ReadP2193DimensionChange(std::string_view body) {
    packet_adapters::detail::PacketCursor cursor(body);
    const auto dimension = cursor.signed32();
    for (unsigned index = 0; index < 3; ++index) cursor.finiteFloat();
    cursor.boolean(); // Respawn
    P2193DimensionChange change;
    if (cursor.boolean()) change.loadingScreenId = cursor.little32();
    if (!cursor.finished() || dimension < 0 || dimension > 2) return std::nullopt;
    return change;
}

class P2193DimensionTransition {
    struct Destination {
        explicit Destination(P2193DimensionChange change) : screen(change.loadingScreenId) {}
        std::optional<std::uint32_t> screen;
        std::thread::id writer = std::this_thread::get_id();
        MinecartIdentities minecarts;
    };

public:
    using Ticket = std::shared_ptr<const Destination>;

    P2193DimensionTransition() = default;
    // World snapshots own their committed state, never another writer's tickets.
    P2193DimensionTransition(const P2193DimensionTransition& other)
        : mLoadingScreenId(other.mLoadingScreenId), mMinecarts(other.mMinecarts) {}
    P2193DimensionTransition(P2193DimensionTransition&&) noexcept = default;
    P2193DimensionTransition& operator=(P2193DimensionTransition&&) noexcept = default;
    P2193DimensionTransition& operator=(const P2193DimensionTransition& other) {
        if (this != &other) *this = P2193DimensionTransition(other);
        return *this;
    }

    // The ingress lock protects this list, but never spans the native call.
    // A synchronous nested send may complete before its parent.
    [[nodiscard]] Ticket stage(P2193DimensionChange change) {
        return mPending.emplace_back(std::make_shared<Destination>(change));
    }

    void discard(const Ticket& ticket) noexcept {
        std::erase(mPending, ticket);
    }

    [[nodiscard]] bool publish(const Ticket& ticket) noexcept {
        const auto entry = std::find(mPending.begin(), mPending.end(), ticket);
        if (entry == mPending.end() || ticket->writer != std::this_thread::get_id()) return false;
        mLoadingScreenId = ticket->screen;
        mMinecarts = std::move((*entry)->minecarts);
        // An older native return must not restore its screen or actor list.
        mPending.erase(mPending.begin(), entry + 1);
        return true;
    }

    [[nodiscard]] MinecartIdentities& minecarts() noexcept {
        auto* pending = writerDestination();
        return pending ? pending->minecarts : mMinecarts;
    }

    [[nodiscard]] const MinecartIdentities& minecarts() const noexcept {
        auto* pending = writerDestination();
        return pending ? pending->minecarts : mMinecarts;
    }

    [[nodiscard]] bool acceptLoadingScreen(
        std::int32_t type, std::optional<std::uint32_t> id
    ) {
        // BDS accepts the bootstrap without an ID. For a dimension change the
        // acknowledgement must name the outstanding screen on this generation.
        if (type < 1 || type > 2 || id != mLoadingScreenId) return false;
        if (type == 2) mLoadingScreenId.reset();
        return true;
    }

private:
    [[nodiscard]] Destination* writerDestination() const noexcept {
        for (auto it = mPending.rbegin(); it != mPending.rend(); ++it) {
            if ((*it)->writer == std::this_thread::get_id()) return it->get();
        }
        return nullptr;
    }

    std::optional<std::uint32_t> mLoadingScreenId;
    MinecartIdentities mMinecarts;
    std::vector<std::shared_ptr<Destination>> mPending;
};

} // namespace magicstar
