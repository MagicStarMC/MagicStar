#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerList.h"
#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerSkin.h"
#include "MagicStar/PacketAdapters/P2193/P2193ActorCatalog.h"
#include "MagicStar/PacketAdapters/P2193/P2193BlockProjection.h"
#include "MagicStar/PacketAdapters/P2193/P2193CraftingDirectory.h"
#include "MagicStar/PacketAdapters/P2193/P2193CreativeCatalog.h"
#include "MagicStar/PacketAdapters/P2193/P2193Gameplay.h"
#include "MagicStar/PacketAdapters/P2193/P2193GearContent.h"
#include "MagicStar/PacketAdapters/P2193/P2193InitialWorld.h"
#include "MagicStar/PacketAdapters/P2193/P2193InventoryFeedback.h"
#include "MagicStar/PacketAdapters/P2193/P2193TelemetryAttributes.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockUpdateConversion.h"
#include "MagicStar/PacketAdapters/P2225/P2225ChunkConversion.h"
#include "MagicStar/PacketAdapters/P2225/P2225LegacyLevelEvent.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace magicstar::packet_adapters {

enum class P2193WorldSendDisposition { Reject, Skip, Forward };
enum class P2193WorldRequirement {
    PackStackConfirmed, AwaitingStartGame, StartGameForwarded,
    AwaitingItemRegistry, AwaitingBiomes, BiomesForwarded, Feedback, BoundFeedback,
};
enum class P2193WorldPayload {
    Unrouted, NativeBody, Spawn, StartGame, AddPlayer, AddActor, AddItemActor, BlockUpdate,
    LevelEvent, ActorEvent, InventoryTransaction, ItemTransport, ActorData, Animate, Respawn,
    RecipeDirectory, LevelChunk, PlayerList, Telemetry, Trade, Equip, PlayerSkin,
    ActorCatalog, Biomes, CompletedUsingItem, CreativeContent, StackResponse, ItemRegistry,
    ActorProperty, SubChunk, DimensionData, RecipeUnlocks, Trim, AttributeLayer,
};

struct P2193WorldRoute {
    std::uint32_t wireId{};
    P2193WorldRequirement requirement = P2193WorldRequirement::BiomesForwarded;
    P2193WorldPayload payload = P2193WorldPayload::Unrouted;
};

// The ordered world route uses the pinned 2225 packet IDs before projection.
[[nodiscard]] inline constexpr P2193WorldRoute DescribeP2193WorldPacket(std::uint32_t id) {
    using Require = P2193WorldRequirement;
    using Payload = P2193WorldPayload;
    switch (id) {
    case 2:   return {id, Require::BiomesForwarded, Payload::Spawn};
    case 11:  return {id, Require::AwaitingStartGame, Payload::StartGame};
    case 12:  return {id, Require::BoundFeedback, Payload::AddPlayer};
    case 13:  return {id, Require::StartGameForwarded, Payload::AddActor};
    case 15:  return {id, Require::BoundFeedback, Payload::AddItemActor};
    case 21:  // UpdateBlock
    case 110: // UpdateBlockSynced
    case 172: // UpdateSubChunkBlocks
        return {id, Require::Feedback, Payload::BlockUpdate};
    case 25:  return {id, Require::Feedback, Payload::LevelEvent};
    case 27:  return {id, Require::BoundFeedback, Payload::ActorEvent};
    case 30:  return {id, Require::Feedback, Payload::InventoryTransaction};
    case 31:  // MobEquipment
    case 32:  // MobArmorEquipment
    case 49:  // InventoryContent
    case 50:  // InventorySlot
        return {id, Require::BoundFeedback, Payload::ItemTransport};
    case 39:  return {id, Require::StartGameForwarded, Payload::ActorData};
    case 44:  return {id, Require::StartGameForwarded, Payload::Animate};
    case 45:  return {id, Require::BiomesForwarded, Payload::Respawn};
    case 52:  return {id, Require::BoundFeedback, Payload::RecipeDirectory};
    case 58:  return {id, Require::BiomesForwarded, Payload::LevelChunk};
    case 63:  return {id, Require::PackStackConfirmed, Payload::PlayerList};
    case 65:  return {id, Require::Feedback, Payload::Telemetry};
    case 80:  return {id, Require::BoundFeedback, Payload::Trade};
    case 81:  return {id, Require::BoundFeedback, Payload::Equip};
    case 93:  return {id, Require::StartGameForwarded, Payload::PlayerSkin};
    case 119: return {id, Require::BiomesForwarded, Payload::ActorCatalog};
    case 122: return {id, Require::AwaitingBiomes, Payload::Biomes};
    case 142: return {id, Require::BoundFeedback, Payload::CompletedUsingItem};
    case 145: return {id, Require::BoundFeedback, Payload::CreativeContent};
    case 148: return {id, Require::Feedback, Payload::StackResponse};
    case 162: return {id, Require::AwaitingItemRegistry, Payload::ItemRegistry};
    case 165: return {id, Require::StartGameForwarded, Payload::ActorProperty};
    case 174: return {id, Require::BiomesForwarded, Payload::SubChunk};
    case 180: return {id, Require::PackStackConfirmed, Payload::DimensionData};
    case 199: return {id, Require::BoundFeedback, Payload::RecipeUnlocks};
    case 302: return {id, Require::BoundFeedback, Payload::Trim};
    case 345: return {id, Require::Feedback, Payload::AttributeLayer};

    case 17:  // TakeItemActor
    case 48:  // PlayerHotbar
        return {id, Require::BoundFeedback, Payload::NativeBody};
    case 313: // JigsawStructureData
    case 337: // VoxelShapes
    case 344: // SyncWorldClocks
        return {id, Require::PackStackConfirmed, Payload::NativeBody};

    // These world, actor and movement fields use the shared native body.
    case 10:  // SetTime
    case 14:  // RemoveActor
    case 16:  // ServerPlayerPostMovePosition
    case 18:  // MoveActorAbsolute
    case 19:  // MovePlayer
    case 29:  // UpdateAttributes
    case 40:  // SetActorMotion
    case 41:  // SetActorLink
    case 42:  // SetHealth
    case 43:  // SetSpawnPosition
    case 59:  // SetCommandsEnabled
    case 60:  // SetDifficulty
    case 70:  // ChunkRadiusUpdated
    case 72:  // GameRulesChanged
    case 111: // MoveActorDelta
    case 121: // NetworkChunkPublisherUpdate
    case 157: // MotionPredictionHints
    case 160: // PlayerFogSetting
    case 161: // CorrectPlayerMovePrediction
    case 187: // UpdateAbilities
    case 188: // UpdateAdventureSettings
    case 196: // PlayerClientInputPermissions
    case 318: // MovementEffect
    case 327: // ClientboundControlSchemeSet
        return {id, Require::StartGameForwarded, Payload::NativeBody};
    default:
        return {};
    }
}

struct P2193WorldCodecInputs {
    std::uint64_t runtimeId{};
    const P2193ItemBinding* itemBinding = nullptr;
    const P2193RecipeCatalog* recipes = nullptr;
    P2193RegistrySha256 digest = nullptr;
    const P2225MinecartDisplayActor* minecart = nullptr;
};

// A correction with no items and a stack acknowledgement need no item IDs.
// They still enter the same FIFO when an earlier inventory update is waiting.
[[nodiscard]] inline P2193InventoryStatus InspectP2193InitialInventory(
    P2193WorldRoute route, std::string_view body) {
    using Status = P2193InventoryStatus;
    if (body.empty()) return Status::Malformed;
    if (body.size() > kP2193InventoryBodyBudget) return Status::TooLarge;
    if (route.payload == P2193WorldPayload::StackResponse) return ValidateP2225StackResponseForP2193(body);
    if (route.payload == P2193WorldPayload::InventoryTransaction) {
        std::string correction;
        return ConvertP2225BootstrapInventoryTransactionToP2193(body, correction);
    }
    return Status::Unsupported;
}

struct P2193PreparedWorldPayload {
    P2193WorldSendDisposition disposition = P2193WorldSendDisposition::Reject;
    std::string bytes{};
    std::optional<std::uint64_t> announcedRuntimeId{};
    std::shared_ptr<const P2193ItemBinding> itemRegistry{};
    std::shared_ptr<const P2193RecipeCatalog> nextRecipes{};
};

[[nodiscard]] inline P2193PreparedWorldPayload PrepareP2193TerrainPayload(
    P2193WorldRoute route, std::string_view native) {
    using Disposition = P2193WorldSendDisposition;
    using Payload = P2193WorldPayload;
    using Status = P2225ChunkConversionStatus;
    std::string converted;
    Status status;
    switch (route.payload) {
    case Payload::LevelChunk:
        status = ConvertP2225LevelChunkToP2193(native, converted);
        break;
    case Payload::SubChunk:
        status = ConvertP2225SubChunkToP2193(native, converted);
        break;
    case Payload::BlockUpdate:
        status = detail::ConvertBlockUpdate<detail::P2193ChunkTarget>(route.wireId, native, converted);
        if (status == Status::Unsupported) return {Disposition::Skip};
        break;
    default:
        return {};
    }
    if (status != Status::Converted) return {};
    return {Disposition::Forward, std::move(converted)};
}

[[nodiscard]] inline P2193PreparedWorldPayload PrepareP2193WorldPayload(
    P2193WorldRoute route, std::string native, const P2193WorldCodecInputs& inputs) {
    using Disposition = P2193WorldSendDisposition;
    using Payload = P2193WorldPayload;
    if ((route.requirement == P2193WorldRequirement::BoundFeedback && !inputs.itemBinding) ||
        (route.payload == Payload::RecipeUnlocks && !inputs.recipes)) return {Disposition::Skip};
    auto projection = P2193PreparedWorldPayload{Disposition::Forward};
    auto& converted = projection.bytes;
    switch (route.payload) {
    case Payload::Unrouted:
        return {};
    case Payload::NativeBody:
        converted = std::move(native);
        break;
    case Payload::Telemetry:
        if (ConvertP2225LegacyTelemetryToP2193(native, inputs.itemBinding, converted) !=
            P2168TelemetryStatus::Converted) return {Disposition::Skip};
        break;
    case Payload::AttributeLayer: {
        using Status = P2168AttributeLayerStatus;
        const auto status = ConvertP2225AttributeLayerToP2193(native, converted);
        if (status != Status::kConverted && status != Status::kConvertedWithOmissions)
            return {Disposition::Skip};
        break;
    }
    case Payload::DimensionData:
        if (ConvertP2225DimensionDataToP2193(native, converted) !=
            P2193DimensionDataStatus::Converted) return {};
        break;
    case Payload::Trade:
    case Payload::Equip:
    case Payload::Trim: {
        const bool valid = route.payload == Payload::Trade
            ? ValidateP2193UpdateTrade(native, *inputs.itemBinding)
            : route.payload == Payload::Equip
                ? ValidateP2193UpdateEquip(native, *inputs.itemBinding)
                : ValidateP2193TrimData(native, *inputs.itemBinding);
        if (!valid) return {Disposition::Skip};
        converted = std::move(native);
        break;
    }
    case Payload::RecipeDirectory: {
        using Status = P2225InventoryConversionStatus;
        auto next = inputs.recipes ? std::make_shared<P2193RecipeCatalog>(*inputs.recipes)
                                   : std::make_shared<P2193RecipeCatalog>();
        const auto status = ConvertP2225CraftingDataToP2193(
            native, *inputs.itemBinding, converted, *next);
        if (status == Status::Unsupported) return {Disposition::Skip};
        if (status != Status::Converted) return {};
        projection.nextRecipes = std::move(next);
        break;
    }
    case Payload::RecipeUnlocks: {
        using Status = P2225InventoryConversionStatus;
        const auto status = ConvertP2225RecipeUnlocksToP2193(native, *inputs.recipes, converted);
        if (status == Status::Unsupported) return {Disposition::Skip};
        if (status != Status::Converted) return {};
        break;
    }
    case Payload::CreativeContent: {
        using Status = P2225InventoryConversionStatus;
        const auto status = ConvertP2225CreativeContentToP2193(native, converted, *inputs.itemBinding);
        if (status == Status::Unsupported) return {Disposition::Skip};
        if (status != Status::Converted) return {};
        break;
    }
    case Payload::InventoryTransaction: {
        using Status = P2193InventoryStatus;
        const auto status = inputs.itemBinding
            ? ConvertP2225InventoryTransactionToP2193(native, converted, *inputs.itemBinding)
            : ConvertP2225BootstrapInventoryTransactionToP2193(native, converted);
        if (status == Status::Unsupported) return {Disposition::Skip};
        if (status != Status::Converted) return {};
        break;
    }
    case Payload::StartGame: {
        if (ConvertP2225VanillaStartGameToP2193(native, converted, inputs.digest) !=
            StartGameConversionStatus::Converted) return {};
        // The validated StartGame prefix carries the native runtime ID in both versions.
        std::size_t offset = 0;
        (void)wire::readVarUInt<std::uint64_t>(converted, offset);
        auto announced = wire::readVarUInt<std::uint64_t>(converted, offset);
        if (!announced || *announced == 0) return {};
        projection.announcedRuntimeId = *announced;
        break;
    }
    case Payload::ItemRegistry: {
        P2193PreparedItemRegistry registry;
        if (PrepareP2193ItemRegistry(native, inputs.digest, registry) != ItemRegistryStatus::Converted)
            return {};
        converted = std::move(registry.body);
        projection.itemRegistry = std::move(registry.binding);
        break;
    }
    case Payload::Biomes: {
        // Vanilla p2225 emitted distinct catalogues for retail and Go p2193 joins.
        if (!inputs.digest || native.size() != 7667) return {};
        const auto hash = inputs.digest(native);
        if (hash != "6c444ef1401a2a7f0dcd1de4eb744b9235b8bd578035f626562e48f732a0fb69" &&
            hash != "c51ab95599555250169fc93ba1b62a107e2bc90b046d01efc97335ab1a200717") return {};
        converted = std::move(native);
        break;
    }
    case Payload::ActorCatalog:
        if (!ConvertP2225ActorCatalogToP2193(native, converted, inputs.digest)) return {};
        break;
    case Payload::ActorProperty:
        if (!IsP2193VanillaActorProperty(native, inputs.digest)) return {};
        converted = std::move(native);
        break;
    case Payload::PlayerList:
        // 2193 and 2168 share the placement of PlayFabID in the skin record.
        if (ConvertP2225PlayerListToP2168(native, converted) != PlayerListConversionStatus::Converted)
            return {};
        break;
    case Payload::PlayerSkin:
        if (ConvertP2225PlayerSkinToP2168(native, converted) != P2168PlayerSkinStatus::kConverted)
            return {};
        break;
    case Payload::Respawn: {
        const auto respawn = ReadBootstrapRespawn(native);
        if (!respawn || respawn->state > 1 ||
            (respawn->player_runtime_id != 0 && respawn->player_runtime_id != inputs.runtimeId)) return {};
        converted = std::move(native);
        break;
    }
    case Payload::LevelChunk:
        if (ConvertP2225LevelChunkToP2193(native, native) != P2225ChunkConversionStatus::Converted)
            return {};
        converted = std::move(native);
        break;
    case Payload::SubChunk:
    case Payload::BlockUpdate:
        return PrepareP2193TerrainPayload(route, native);
    case Payload::AddActor: {
        using Status = P2225ActorDataConversionStatus;
        const auto status = ConvertP2225AddActorToP2193(native, converted);
        if (status == Status::Unsupported) return {Disposition::Skip};
        if (status != Status::Converted) return {};
        break;
    }
    case Payload::ActorData:
        if (ConvertP2225ActorDataToP2193(native, converted, inputs.minecart) !=
            P2225ActorDataConversionStatus::Converted)
            return {};
        break;
    case Payload::AddPlayer:
    case Payload::AddItemActor: {
        using Status = P2225ActorDataConversionStatus;
        const auto status = route.payload == Payload::AddPlayer
            ? ConvertP2225AddPlayerToP2193(native, converted, *inputs.itemBinding)
            : ConvertP2225AddItemActorToP2193(native, converted, *inputs.itemBinding);
        if (status == Status::Unsupported) return {Disposition::Skip};
        if (status != Status::Converted) return {};
        break;
    }
    case Payload::ItemTransport: {
        using Status = P2193InventoryStatus;
        const auto status = ConvertP2225ItemTransportBodyToP2193(
            route.wireId, native, converted, *inputs.itemBinding, inputs.runtimeId);
        if (status == Status::Unsupported) return {Disposition::Skip};
        if (status != Status::Converted) return {};
        break;
    }
    case Payload::LevelEvent: {
        const auto status = detail::ConvertP2225LevelEventBody(native, converted, ProjectP2225BlockNetworkIdToP2193,
            [&](auto id) { return inputs.itemBinding ? inputs.itemBinding->ToTargetItemId(id) : std::nullopt; });
        if (status != LegacyLevelEventStatus::kValidated) return {Disposition::Skip};
        break;
    }
    case Payload::ActorEvent: {
        using Status = P2193InventoryStatus;
        const auto status = ConvertP2225ActorEventToP2193(native, converted, *inputs.itemBinding);
        if (status == Status::Unsupported) return {Disposition::Skip};
        if (status != Status::Converted) return {};
        break;
    }
    case Payload::CompletedUsingItem: {
        using Status = P2193InventoryStatus;
        const auto status = ConvertP2225CompletedUsingItemToP2193(native, converted, *inputs.itemBinding);
        if (status == Status::Unsupported) return {Disposition::Skip};
        if (status != Status::Converted) return {};
        break;
    }
    case Payload::StackResponse: {
        using Status = P2193InventoryStatus;
        const auto status = ValidateP2225StackResponseForP2193(native);
        if (status == Status::Unsupported) return {Disposition::Skip};
        if (status != Status::Converted) return {};
        converted = std::move(native);
        break;
    }
    case Payload::Animate:
        if (ProjectP2225LegacyAnimate(native, converted) != AnimateConversionStatus::Converted)
            return {};
        break;
    case Payload::Spawn:
        if (native != std::string_view("\0\0\0\x03", 4)) return {};
        converted = std::move(native);
        break;
    }
    return projection;
}

} // namespace magicstar::packet_adapters
