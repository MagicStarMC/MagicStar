#pragma once

#include "MagicStar/PacketAdapters/P2193/P2193WorldEgress.h"
#include "MagicStar/Runtime/P2193DimensionTransition.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <thread>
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

    [[nodiscard]] bool allowsEarlyInventory(Route route, bool packStackConfirmed) const {
        return packStackConfirmed && startGameForwarded() &&
               (route.payload == Payload::ItemTransport || route.payload == Payload::InventoryTransaction ||
                route.payload == Payload::StackResponse);
    }

    [[nodiscard]] Disposition reserveSpawnSend() {
        if (mSpawnSendInFlight) return Disposition::Skip;
        mSpawnSendInFlight = true;
        return Disposition::Forward;
    }

    void releaseSpawnSend() { mSpawnSendInFlight = false; }

    [[nodiscard]] P2193DimensionTransition& dimension() { return mDimension; }
    [[nodiscard]] MinecartIdentities& minecarts() { return mDimension.minecarts(); }

    [[nodiscard]] Selection select(Route route, bool packStackConfirmed,
                                   std::optional<std::uint64_t> displayBlockActor = std::nullopt) const {
        auto selection = Selection{admit(route, packStackConfirmed)};
        if (selection.disposition != Disposition::Forward) return selection;
        if (route.requirement == Require::BoundFeedback || observesBinding(route))
            selection.itemBinding = mItemBinding;
        if (route.payload == Payload::ActorData && displayBlockActor)
            selection.minecart = mDimension.minecarts().find(*displayBlockActor);
        return selection;
    }

    // The caller holds the ingress lock. Only the synchronous writer may see
    // pending prerequisites. Inbound readers keep using this committed object.
    using Draft = std::shared_ptr<P2193WorldPublication>;

    [[nodiscard]] P2193WorldPublication const* outbound() const {
        if (!mDraft) return this;
        return mWriter == std::this_thread::get_id() ? mDraft.get() : nullptr;
    }

    [[nodiscard]] P2193WorldPublication* stage(Route route, Draft& root) {
        if (mDraft) return mWriter == std::this_thread::get_id() ? mDraft.get() : nullptr;
        if (route.payload != Payload::StartGame && route.payload != Payload::ItemRegistry &&
            route.payload != Payload::Biomes) return this;
        root = std::make_shared<P2193WorldPublication>(*this);
        mWriter = std::this_thread::get_id();
        mDraft = root;
        return root.get();
    }

    bool discard(Draft const& root) noexcept {
        if (!root || mDraft != root) return false;
        mDraft.reset();
        mWriter = {};
        return true;
    }

    [[nodiscard]] bool publish(Draft const& root) noexcept {
        if (!root || root != mDraft || mWriter != std::this_thread::get_id()) return false;
        // The reservation belongs to the actual connection, never its draft.
        root->mSpawnSendInFlight = mSpawnSendInFlight;
        *this = std::move(*root);
        return true;
    }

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
        if (prepared.minecart && !minecarts().contains(prepared.minecart))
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
        return route.payload == Payload::InventoryTransaction || route.payload == Payload::Telemetry ||
               route.payload == Payload::LevelEvent;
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
    P2193DimensionTransition mDimension;
    std::uint64_t mStartGameRuntimeId = 0;
    bool mBiomesForwarded = false;
    bool mSpawnForwarded = false;
    bool mSpawnSendInFlight = false;
    Draft mDraft;
    std::thread::id mWriter{};
};

} // namespace magicstar
