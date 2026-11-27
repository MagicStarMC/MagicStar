#pragma once

#include "MagicStar/PacketAdapters/p2193_world_egress.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace magicstar {

class P2193WorldPublication {
    using Disposition = packet_adapters::P2193WorldSendDisposition;
    using Require = packet_adapters::P2193WorldRequirement;
    using Payload = packet_adapters::P2193WorldPayload;
    using Route = packet_adapters::P2193WorldRoute;

public:
    using Binding = std::shared_ptr<const packet_adapters::P2193ItemBinding>;

    struct ChestMinecart {
        std::int64_t uniqueId;
        std::uint64_t runtimeId;
    };
    using ChestMinecartIdentity = std::shared_ptr<const ChestMinecart>;

    struct Selection {
        Disposition disposition = Disposition::Reject;
        Binding itemBinding{};
        ChestMinecartIdentity chestMinecart{};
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

    void publishActorIdentity(std::int64_t uniqueId, std::uint64_t runtimeId, std::string_view actorType) {
        std::erase_if(mChestMinecarts, [=](const auto& actor) {
            return actor->uniqueId == uniqueId || actor->runtimeId == runtimeId;
        });
        if (actorType == packet_adapters::kP2193ChestMinecartType) {
            mChestMinecarts.push_back(std::make_shared<const ChestMinecart>(uniqueId, runtimeId));
        }
    }

    void removeActorIdentity(std::int64_t uniqueId) {
        std::erase_if(mChestMinecarts, [uniqueId](const auto& actor) { return actor->uniqueId == uniqueId; });
    }

    void clearChestMinecarts() { mChestMinecarts.clear(); }

    [[nodiscard]] bool isChestMinecartCurrent(const ChestMinecartIdentity& expected) const {
        // A new AddActor gets a distinct identity even when both wire IDs are reused.
        return expected && std::ranges::find(mChestMinecarts, expected) != mChestMinecarts.end();
    }

    [[nodiscard]] Selection select(Route route, bool packStackConfirmed,
                                   std::optional<std::uint64_t> displayBlockActor = std::nullopt) const {
        auto selection = Selection{admit(route, packStackConfirmed)};
        if (selection.disposition != Disposition::Forward) return selection;
        if (route.requirement == Require::BoundFeedback || observesBinding(route))
            selection.itemBinding = mItemBinding;
        if (route.payload == Payload::ActorData && displayBlockActor)
            selection.chestMinecart = chestMinecart(*displayBlockActor);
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
        if (prepared.chestMinecart && !isChestMinecartCurrent(prepared.chestMinecart))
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
    [[nodiscard]] ChestMinecartIdentity chestMinecart(std::uint64_t runtimeId) const {
        const auto actor = std::ranges::find_if(mChestMinecarts, [runtimeId](const auto& candidate) {
            return candidate->runtimeId == runtimeId;
        });
        return actor == mChestMinecarts.end() ? nullptr : *actor;
    }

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
    std::vector<ChestMinecartIdentity> mChestMinecarts;
    std::uint64_t mStartGameRuntimeId = 0;
    bool mBiomesForwarded = false;
    bool mSpawnForwarded = false;
    bool mSpawnSendInFlight = false;
};

} // namespace magicstar
