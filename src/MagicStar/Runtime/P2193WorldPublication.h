#pragma once

#include "MagicStar/PacketAdapters/p2193_world_egress.h"
#include "MagicStar/Runtime/P2193RecipePublication.h"

#include <memory>
#include <optional>
#include <utility>

namespace magicstar {

struct P2193WorldPrerequisites {
    bool packStackConfirmed;
    bool startGameForwarded;
};

class P2193WorldPublication {
    using Disposition = packet_adapters::P2193WorldSendDisposition;
    using Require = packet_adapters::P2193WorldRequirement;
    using Payload = packet_adapters::P2193WorldPayload;
    using Route = packet_adapters::P2193WorldRoute;

public:
    using Binding = std::shared_ptr<const packet_adapters::P2193ItemBinding>;
    using Catalog = P2193RecipePublication::CatalogPtr;

    struct Selection {
        Disposition disposition = Disposition::Reject;
        Binding itemBinding{};
        Catalog recipeCatalog{};
    };

    [[nodiscard]] const Binding& itemBinding() const { return mItemBinding; }
    [[nodiscard]] bool biomesForwarded() const { return mBiomesForwarded; }

    [[nodiscard]] Selection select(Route route, P2193WorldPrerequisites phases) const {
        auto selection = Selection{admit(route, phases)};
        if (selection.disposition != Disposition::Forward) return selection;
        if (route.requirement == Require::BoundFeedback || observesBinding(route))
            selection.itemBinding = mItemBinding;
        if (route.payload == Payload::RecipeDirectory || route.payload == Payload::RecipeUnlocks) {
            auto catalog = mRecipes.snapshot();
            if (!catalog || (route.payload == Payload::RecipeUnlocks && !*catalog))
                return {Disposition::Skip};
            selection.recipeCatalog = std::move(*catalog);
        }
        return selection;
    }

    // The current generation is locked by the caller. Publication must be
    // visible to any packet sent reentrantly by the native writer.
    [[nodiscard]] Disposition commit(Route route, P2193WorldPrerequisites phases,
                                     const Selection& prepared, Binding registry) {
        if (prepared.disposition != Disposition::Forward) return prepared.disposition;
        if (!isFeedback(route) && admit(route, phases) != Disposition::Forward)
            return Disposition::Reject;
        if (route.requirement == Require::BoundFeedback && mItemBinding != prepared.itemBinding)
            return Disposition::Reject;
        if (observesBinding(route) && mItemBinding != prepared.itemBinding)
            return Disposition::Skip;
        if (route.payload == Payload::RecipeDirectory && !mRecipes.begin(prepared.recipeCatalog))
            return Disposition::Skip;
        if (route.payload == Payload::RecipeUnlocks && mRecipes.snapshot() != std::optional{prepared.recipeCatalog})
            return Disposition::Skip;
        if (route.payload == Payload::ItemRegistry) {
            if (!registry) return Disposition::Reject;
            mItemBinding = std::move(registry);
        } else if (route.payload == Payload::Biomes) {
            mBiomesForwarded = true;
        }
        return Disposition::Forward;
    }

    void completeRecipeSend(Catalog catalog) {
        (void)mRecipes.finish(std::move(catalog));
    }

private:
    [[nodiscard]] static bool isFeedback(Route route) {
        return route.requirement == Require::Feedback || route.requirement == Require::BoundFeedback;
    }
    [[nodiscard]] static bool observesBinding(Route route) {
        return route.payload == Payload::InventoryTransaction || route.payload == Payload::Telemetry;
    }
    [[nodiscard]] Disposition admit(Route route, P2193WorldPrerequisites phases) const {
        if (route.payload == Payload::Unrouted) return Disposition::Reject;
        if (isFeedback(route)) {
            if (!phases.packStackConfirmed || !phases.startGameForwarded ||
                (route.requirement == Require::BoundFeedback && !mItemBinding)) return Disposition::Skip;
            return Disposition::Forward;
        }
        if (!phases.packStackConfirmed) return Disposition::Reject;
        if (route.requirement == Require::PackStackConfirmed) return Disposition::Forward;
        if (!phases.startGameForwarded) {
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
    P2193RecipePublication mRecipes;
    bool mBiomesForwarded = false;
};

} // namespace magicstar
