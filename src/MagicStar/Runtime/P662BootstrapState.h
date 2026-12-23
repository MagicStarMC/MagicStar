#pragma once

#include <cstdint>
#include "MagicStar/Runtime/P120MainInventoryDisplayState.h"

namespace magicstar {

// The retained 662 generation never enters generic 685/924 gameplay routing.
enum class P662BootstrapSend : std::uint8_t {
    Omit, StartGame, NativeRegistry, ActorDirectory, BiomeDirectory, InitialControl,
    ChunkPublisher, LevelChunk, SubChunk, BlockUpdate, CreativeCatalogue, RecipeCatalogue, SelfMovement, InventoryDisplay,
};

[[nodiscard]] constexpr P662BootstrapSend P662BootstrapSendKind(std::uint32_t id) noexcept {
    switch (id) {
    case 11: return P662BootstrapSend::StartGame;
    case 162: return P662BootstrapSend::NativeRegistry;
    case 119: return P662BootstrapSend::ActorDirectory;
    case 122: return P662BootstrapSend::BiomeDirectory;
    case 10: case 43: case 59: case 60: case 62: case 70: case 188:
        return P662BootstrapSend::InitialControl;
    case 121: return P662BootstrapSend::ChunkPublisher;
    case 58: return P662BootstrapSend::LevelChunk;
    case 174: return P662BootstrapSend::SubChunk;
    case 21: return P662BootstrapSend::BlockUpdate;
    case 52: return P662BootstrapSend::RecipeCatalogue;
    case 145: return P662BootstrapSend::CreativeCatalogue;
    case 19: case 40: case 161: return P662BootstrapSend::SelfMovement;
    case 31: case 32: case 49: case 50: return P662BootstrapSend::InventoryDisplay;
    default: return P662BootstrapSend::Omit;
    }
}

struct P662BootstrapState {
    P120MainInventoryDisplayState mainInventory;
    bool sourceRegistryObserved = false;
    bool actorsForwarded = false;
    bool biomesForwarded = false;
    bool creativeForwarded = false;
    bool chunkPublisherForwarded = false;
    bool levelChunkForwarded = false;
    bool spawnInFlight = false;
    bool spawnForwarded = false;
    bool localInitialisationForwarded = false;
    bool nativeInitialized = false; // Observed on the real level thread, not just a forwarded #113.

    [[nodiscard]] constexpr bool canForwardMovement() const noexcept {
        return spawnForwarded && localInitialisationForwarded && nativeInitialized;
    }

    [[nodiscard]] constexpr bool terrainPermitted() const noexcept {
        return actorsForwarded && biomesForwarded;
    }

    [[nodiscard]] constexpr bool spawnPrerequisites() const noexcept {
        return terrainPermitted() && sourceRegistryObserved && creativeForwarded &&
               chunkPublisherForwarded && levelChunkForwarded;
    }

    [[nodiscard]] constexpr bool canForwardSpawn() const noexcept {
        return spawnPrerequisites() && !spawnInFlight && !spawnForwarded;
    }
};

} // namespace magicstar
