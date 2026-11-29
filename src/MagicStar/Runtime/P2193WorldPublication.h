#pragma once

#include "MagicStar/PacketAdapters/P2193/P2193WorldEgress.h"
#include "MagicStar/Runtime/MinecartIdentities.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <utility>

namespace magicstar {

class P2193WorldPublication {
    using Disposition = packet_adapters::P2193WorldSendDisposition;
    using Require = packet_adapters::P2193WorldRequirement;
    using Payload = packet_adapters::P2193WorldPayload;
    using Route = packet_adapters::P2193WorldRoute;

public:
    using Binding = std::shared_ptr<const packet_adapters::P2193ItemBinding>;

    struct Selection {
        Disposition disposition = Disposition::Reject;
        Binding itemBinding{};
        MinecartIdentities::Identity minecart{};
    };

    [[nodiscard]] std::uint64_t startGameRuntimeId() const { return mStartGameRuntimeId; }
    [[nodiscard]] bool startGameForwarded() const { return mStartGameRuntimeId != 0; }
    [[nodiscard]] bool spawnForwarded() const { return mSpawnForwarded; }
    [[nodiscard]] const Binding& itemBinding() const { return mItemBinding; }
    [[nodiscard]] bool biomesForwarded() const { return mBiomesForwarded; }

    [[nodiscard]] Disposition reserveSpawnSend() {
        if (mSpawnSendInFlight) return Disposition::Skip;
        mSpawnSendInFlight = true;
        return Disposition::Forward;
    }

    void releaseSpawnSend() { mSpawnSendInFlight = false; }

    [[nodiscard]] MinecartIdentities& minecarts() { return mMinecarts; }

    [[nodiscard]] Selection select(Route route, bool packStackConfirmed,
                                   std::optional<std::uint64_t> displayBlockActor = std::nullopt) const {
        auto selection = Selection{admit(route, packStackConfirmed)};
        if (selection.disposition != Disposition::Forward) return selection;
        if (route.requirement == Require::BoundFeedback || observesBinding(route))
            selection.itemBinding = mItemBinding;
        if (route.payload == Payload::ActorData && displayBlockActor)
            selection.minecart = mMinecarts.find(*displayBlockActor);
        return selection;
    }

    // The current generation is locked by the caller. Publication must be
    // visible to any packet sent reentrantly by the native writer.
    [[nodiscard]] Disposition commit(Route route, bool packStackConfirmed,
                                     const Selection& prepared,
                                     packet_adapters::P2193PreparedWorldPayload& projected) {
        if (prepared.disposition != Disposition::Forward) return prepared.disposition;
        if (!isFeedback(route) && admit(route, packStackConfirmed) != Disposition::Forward)
            return Disposition::Reject;
        if (route.requirement == Require::BoundFeedback && mItemBinding != prepared.itemBinding)
            return Disposition::Reject;
        if (observesBinding(route) && mItemBinding != prepared.itemBinding)
            return Disposition::Skip;
        if (prepared.minecart && !mMinecarts.contains(prepared.minecart))
            return Disposition::Skip;
        if (route.payload == Payload::StartGame) {
            if (!projected.announcedRuntimeId || *projected.announcedRuntimeId == 0) return Disposition::Reject;
            mStartGameRuntimeId = *projected.announcedRuntimeId;
        } else if (route.payload == Payload::ItemRegistry) {
            if (!projected.itemRegistry) return Disposition::Reject;
            mItemBinding = std::move(projected.itemRegistry);
        } else if (route.payload == Payload::Biomes) {
            mBiomesForwarded = true;
        } else if (route.payload == Payload::Spawn) {
            mSpawnForwarded = true;
        }
        return Disposition::Forward;
    }

private:
    [[nodiscard]] static bool isFeedback(Route route) {
        return route.requirement == Require::Feedback || route.requirement == Require::BoundFeedback;
    }
    [[nodiscard]] static bool observesBinding(Route route) {
        return route.payload == Payload::InventoryTransaction || route.payload == Payload::Telemetry;
    }
    [[nodiscard]] Disposition admit(Route route, bool packStackConfirmed) const {
        if (route.payload == Payload::Unrouted) return Disposition::Reject;
        if (isFeedback(route)) {
            if (!packStackConfirmed || !startGameForwarded() ||
                (route.requirement == Require::BoundFeedback && !mItemBinding)) return Disposition::Skip;
            return Disposition::Forward;
        }
        if (!packStackConfirmed) return Disposition::Reject;
        if (route.requirement == Require::PackStackConfirmed) return Disposition::Forward;
        if (!startGameForwarded()) {
            return route.requirement == Require::AwaitingStartGame ? Disposition::Forward : Disposition::Reject;
        }
        if (route.requirement == Require::StartGameForwarded) return Disposition::Forward;
        if (!mItemBinding) {
            return route.requirement == Require::AwaitingItemRegistry ? Disposition::Forward : Disposition::Reject;
        }
        if (!mBiomesForwarded) {
            return route.requirement == Require::AwaitingBiomes ? Disposition::Forward : Disposition::Reject;
        }
        return route.requirement == Require::BiomesForwarded ? Disposition::Forward : Disposition::Reject;
    }

    Binding mItemBinding;
    MinecartIdentities mMinecarts;
    std::uint64_t mStartGameRuntimeId = 0;
    bool mBiomesForwarded = false;
    bool mSpawnForwarded = false;
    bool mSpawnSendInFlight = false;
};

} // namespace magicstar
