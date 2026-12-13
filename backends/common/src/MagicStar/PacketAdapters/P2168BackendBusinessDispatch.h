#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P2168AddActorToP2225.h"
#include "MagicStar/PacketAdapters/P2168AvailableCommandsToP2225.h"
#include "MagicStar/PacketAdapters/P2168BackendActorUpdates.h"
#include "MagicStar/PacketAdapters/P2168BackendBootstrapBodies.h"
#include "MagicStar/PacketAdapters/P2168BackendCommands.h"
#include "MagicStar/PacketAdapters/P2168BackendHealth.h"
#include "MagicStar/PacketAdapters/P2168BackendInventoryFeedback.h"
#include "MagicStar/PacketAdapters/P2168BlockUpdatesToP2225.h"
#include "MagicStar/PacketAdapters/P2168ChunkToP2225.h"
#include "MagicStar/PacketAdapters/P2168CraftingDataToP2225.h"
#include "MagicStar/PacketAdapters/P2168CreativeContentToP2225.h"
#include "MagicStar/PacketAdapters/P2168DimensionDataToP2225.h"
#include "MagicStar/PacketAdapters/P2168InventoryToP2225.h"
#include "MagicStar/PacketAdapters/P2168ItemRegistryToP2225.h"
#include "MagicStar/PacketAdapters/P2168StartGameToP2225.h"
#include "MagicStar/PacketAdapters/P2168SubChunkToP2225.h"
#include "MagicStar/PacketAdapters/P2225BasicStackRequestToP2168.h"
#include "MagicStar/PacketAdapters/P2225ItemUseToP2168.h"
#include "MagicStar/PacketAdapters/P2225PlayerAuthInputToP2168.h"
#include "MagicStar/PacketAdapters/P2225SoundReader.h"

namespace magicstar::packet_adapters {

enum class P2168BackendBusinessDisposition { Convert, VerifiedPassThrough, Reject };

[[nodiscard]] constexpr P2168BackendBusinessDisposition P2168BackendBusinessEgressRoute(
    std::uint32_t id) {
  using Route = P2168BackendBusinessDisposition;
  switch (id) {
    case 11:   // StartGame
    case 13:   // AddActor
    case 15:   // AddItemActor
    case 18:   // MoveActorAbsolute
    case 21:   // UpdateBlock
    case 30:   // InventoryTransaction
    case 31:   // MobEquipment
    case 32:   // MobArmorEquipment
    case 49:   // InventoryContent
    case 50:   // InventorySlot
    case 52:   // CraftingData
    case 58:   // LevelChunk
    case 76:   // AvailableCommands
    case 110:  // UpdateBlockSynced
    case 111:  // MoveActorDelta
    case 145:  // CreativeContent
    case 148:  // ItemStackResponse
    case 162:  // ItemRegistry
    case 172:  // UpdateSubChunkBlocks
    case 174:  // SubChunk
    case 180:  // DimensionData
      return Route::Convert;
    case 2:    // PlayStatus
    case 6:    // ResourcePacksInfo
    case 7:    // ResourcePackStack
    case 10:   // SetTime
    case 14:   // RemoveActor
    case 17:   // TakeItemActor
    case 19:   // MovePlayer
    case 26:   // BlockEvent
    case 29:   // UpdateAttributes
    case 39:   // SetActorData
    case 42:   // SetHealth
    case 45:   // Respawn
    case 46:   // ContainerOpen
    case 47:   // ContainerClose
    case 56:   // BlockActorData
    case 59:   // SetCommandsEnabled
    case 60:   // SetDifficulty
    case 70:   // ChunkRadiusUpdated
    case 79:   // CommandOutput
    case 82:   // ResourcePackDataInfo
    case 83:   // ResourcePackChunkData
    case 115:  // NetworkStackLatency
    case 119:  // AvailableActorIdentifiers
    case 121:  // NetworkChunkPublisherUpdate
    case 122:  // BiomeDefinitionList
    case 123:  // LevelSoundEvent
    case 161:  // CorrectPlayerMovePrediction
    case 199:  // UnlockedRecipes
      return Route::VerifiedPassThrough;
    default:
      return Route::Reject;
  }
}

[[nodiscard]] constexpr P2168BackendBusinessDisposition P2168BackendBusinessIngressRoute(
    std::uint32_t id) {
  using Route = P2168BackendBusinessDisposition;
  switch (id) {
    case 30:   // InventoryTransaction
    case 31:   // MobEquipment
    case 33:   // Personal inventory interaction
    case 144:  // PlayerAuthInput
    case 147:  // ItemStackRequest
      return Route::Convert;
    case 8:    // ResourcePackClientResponse
    case 45:   // Respawn
    case 47:   // ContainerClose
    case 69:   // RequestChunkRadius
    case 77:   // CommandRequest
    case 84:   // ResourcePackChunkRequest
    case 113:  // SetLocalPlayerAsInitialized
    case 115:  // NetworkStackLatency
    case 129:  // ClientCacheStatus
    case 175:  // SubChunkRequest
    case 312:  // ServerboundLoadingScreen
    case 340:  // ResourcePacksReadyForValidation
      return Route::VerifiedPassThrough;
    default:
      return Route::Reject;
  }
}

enum class P2168BackendBusinessStatus {
  Converted,
  VerifiedPassThrough,
  Rejected,
  Malformed,
  Unsupported,
  TooLarge,
  UnsupportedWorld,
  UnsupportedPalette,
  RegistryNotPublished,
};

namespace detail {

using P2168RegistryPublicationState = std::atomic<std::shared_ptr<const P2168ToP2225ItemBinding>>;

template <typename CodecStatus>
[[nodiscard]] constexpr P2168BackendBusinessStatus P2168BusinessCodecStatus(CodecStatus status) {
  using Business = P2168BackendBusinessStatus;
  switch (status) {
    case CodecStatus::Converted: return Business::Converted;
    case CodecStatus::Malformed: return Business::Malformed;
    case CodecStatus::Unsupported: return Business::Unsupported;
    case CodecStatus::TooLarge: return Business::TooLarge;
  }
  return Business::Unsupported;
}

[[nodiscard]] constexpr P2168BackendBusinessStatus P2168BusinessCodecStatus(
    StartGameConversionStatus status) {
  using Business = P2168BackendBusinessStatus;
  switch (status) {
    case StartGameConversionStatus::Converted: return Business::Converted;
    case StartGameConversionStatus::InvalidCanonicalBody: return Business::Malformed;
    case StartGameConversionStatus::UnsupportedWorld: return Business::UnsupportedWorld;
    case StartGameConversionStatus::CapacityExceeded: return Business::TooLarge;
    case StartGameConversionStatus::UnsupportedPalette: return Business::UnsupportedPalette;
  }
  return Business::Unsupported;
}

[[nodiscard]] constexpr P2168BackendBusinessStatus P2168BootstrapStatus(P2168BootstrapBodyStatus status) {
  using Body = P2168BootstrapBodyStatus;
  using Business = P2168BackendBusinessStatus;
  switch (status) {
    case Body::Valid: return Business::VerifiedPassThrough;
    case Body::Malformed: return Business::Malformed;
    case Body::Unsupported: return Business::Unsupported;
    case Body::TooLarge: return Business::TooLarge;
  }
  return Business::Unsupported;
}

[[nodiscard]] inline P2168BackendBusinessStatus ValidateP2168BusinessEgressBody(
    std::uint32_t id, std::string_view body) {
  using Status = P2168BackendBusinessStatus;
  switch (id) {
    case 29:
    case 42:
      return P2168BootstrapStatus(ValidateP2168HealthBodyForP2225(id, body));
    case 14:
    case 17:
    case 19:
    case 39: {
      const auto status = P2168BusinessCodecStatus(ValidateP2168ActorUpdateForP2225(id, body));
      return status == Status::Converted ? Status::VerifiedPassThrough : status;
    }
    case 79:
      if (body.size() > kAvailableCommandsBodyBudget) return Status::TooLarge;
      return ValidateP2168PlayerCommandOutputForP2225(body) ? Status::VerifiedPassThrough : Status::Malformed;
    case 123: {
      P2225LevelSoundEventView sound;
      const auto status = ReadP2225LevelSoundEvent(body, sound);
      if (status == SoundConversionStatus::TooLarge) return Status::TooLarge;
      if (status != SoundConversionStatus::Converted) return Status::Malformed;
      return sound.sound_name == "burp" && sound.entity_type == "minecraft:player" && sound.extra_data == -1
                 ? Status::VerifiedPassThrough : Status::Unsupported;
    }
    case 199: {
      const auto status = P2168BusinessCodecStatus(ValidateP2168RecipeUnlocksForP2225(body));
      return status == Status::Converted ? Status::VerifiedPassThrough : status;
    }
    default:
      return P2168BootstrapStatus(ValidateP2168BackendBootstrapEgressBody(id, body));
  }
}

}  // namespace detail

class P2168BackendBusinessPublication;

class P2168PreparedBusinessEgress {
 public:
  [[nodiscard]] std::string_view body() const { return body_; }

 private:
  friend class P2168BackendBusinessPublication;
  friend P2168BackendBusinessStatus DispatchP2168BusinessToP2225(
      std::uint32_t, std::string_view, std::string_view, const P2168BackendBusinessPublication&,
      P2168PreparedBusinessEgress&, P2168ToP2225RegistrySha256);

  std::string body_;
  std::shared_ptr<const P2168ToP2225ItemBinding> registry_;
  std::weak_ptr<const detail::P2168RegistryPublicationState> publication_;
};

class P2168BackendBusinessPublication {
 public:
  P2168BackendBusinessPublication() = default;
  P2168BackendBusinessPublication(const P2168BackendBusinessPublication&) = delete;
  P2168BackendBusinessPublication& operator=(const P2168BackendBusinessPublication&) = delete;

  [[nodiscard]] std::shared_ptr<const P2168ToP2225ItemBinding> RegistrySnapshot() const {
    return registry_->load(std::memory_order_acquire);
  }

  [[nodiscard]] bool AcknowledgeRegistryDelivery(const P2168PreparedBusinessEgress& delivered) {
    if (!delivered.registry_ || delivered.publication_.lock() != registry_) return false;
    // Each candidate passed the same canonical gates. Retain readers' first published snapshot.
    std::shared_ptr<const P2168ToP2225ItemBinding> unpublished;
    (void)registry_->compare_exchange_strong(unpublished, delivered.registry_,
                                            std::memory_order_release, std::memory_order_relaxed);
    return true;
  }

 private:
  friend P2168BackendBusinessStatus DispatchP2168BusinessToP2225(
      std::uint32_t, std::string_view, std::string_view, const P2168BackendBusinessPublication&,
      P2168PreparedBusinessEgress&, P2168ToP2225RegistrySha256);

  // The shared state identifies this connection even if its publication's address is reused.
  std::shared_ptr<detail::P2168RegistryPublicationState> registry_ =
      std::make_shared<detail::P2168RegistryPublicationState>();
};

[[nodiscard]] inline P2168BackendBusinessStatus DispatchP2168BusinessToP2225(
    std::uint32_t id, std::string_view body, std::string_view target_definitions,
    const P2168BackendBusinessPublication& publication, P2168PreparedBusinessEgress& output,
    P2168ToP2225RegistrySha256 sha256 = nullptr) {
  using Status = P2168BackendBusinessStatus;
  using detail::P2168BusinessCodecStatus;

  P2168PreparedBusinessEgress prepared;
  if (P2168BackendBusinessEgressRoute(id) == P2168BackendBusinessDisposition::VerifiedPassThrough) {
    const auto status = detail::ValidateP2168BusinessEgressBody(id, body);
    if (status != Status::VerifiedPassThrough) return status;
    prepared.body_.assign(body);
    output = std::move(prepared);
    return status;
  }
  Status status;
  switch (id) {
    case 11:
      status = P2168BusinessCodecStatus(ConvertP2168StartGameToP2225(body, target_definitions, prepared.body_));
      break;
    case 13:
      status = P2168BusinessCodecStatus(ConvertP2168AddActorToP2225(body, prepared.body_));
      break;
    case 15: {
      const auto binding = publication.RegistrySnapshot();
      if (!binding) return Status::RegistryNotPublished;
      status = P2168BusinessCodecStatus(ConvertP2168AddItemActorToP2225(body, prepared.body_, *binding));
      break;
    }
    case 21:
    case 110:
    case 172:
      status = P2168BusinessCodecStatus(ConvertP2168BlockUpdateToP2225(id, body, prepared.body_));
      break;
    case 30: {
      const auto binding = publication.RegistrySnapshot();
      if (!binding) return Status::RegistryNotPublished;
      status = P2168BusinessCodecStatus(ConvertP2168BackendConsumeReplyToP2225(body, prepared.body_, *binding));
      break;
    }
    case 31:
    case 32:
    case 49:
    case 50: {
      const auto binding = publication.RegistrySnapshot();
      if (!binding) {
        if (id != 50) return Status::RegistryNotPublished;
        status = P2168BusinessCodecStatus(ConvertP2168EmptyInventorySlotToP2225(body, prepared.body_));
        if (status == Status::Unsupported) return Status::RegistryNotPublished;
      } else if (id == 31) {
        status = P2168BusinessCodecStatus(ConvertP2168MobEquipmentToP2225(body, prepared.body_, *binding));
      } else if (id == 32) {
        status = P2168BusinessCodecStatus(ConvertP2168MobArmorEquipmentToP2225(body, prepared.body_, *binding));
      } else if (id == 49) {
        status = P2168BusinessCodecStatus(ConvertP2168InventoryContentToP2225(body, prepared.body_, *binding));
      } else {
        status = P2168BusinessCodecStatus(ConvertP2168InventorySlotToP2225(body, prepared.body_, *binding));
      }
      break;
    }
    case 52:
    case 145: {
      const auto binding = publication.RegistrySnapshot();
      if (!binding) return Status::RegistryNotPublished;
      status = P2168BusinessCodecStatus(id == 52
          ? ConvertP2168CraftingDataToP2225(body, prepared.body_, *binding)
          : ConvertP2168CreativeContentToP2225(body, prepared.body_, *binding));
      break;
    }
    case 58:
      status = P2168BusinessCodecStatus(ConvertP2168LevelChunkToP2225(body, prepared.body_));
      break;
    case 76:
      switch (ConvertP2168AvailableCommandsToP2225(body, prepared.body_)) {
        case AvailableCommandsConversionStatus::Converted: status = Status::Converted; break;
        case AvailableCommandsConversionStatus::InvalidBody: return Status::Malformed;
        case AvailableCommandsConversionStatus::UnsupportedParameter: return Status::Unsupported;
        case AvailableCommandsConversionStatus::CapacityExceeded: return Status::TooLarge;
      }
      break;
    case 18:
    case 111:
      status = P2168BusinessCodecStatus(ConvertP2168ActorUpdateToP2225(id, body, prepared.body_));
      break;
    case 148:
      status = P2168BusinessCodecStatus(ConvertP2168StackResponseToP2225(body, prepared.body_));
      break;
    case 162: {
      P2168PreparedItemRegistryToP2225 registry;
      status = P2168BusinessCodecStatus(PrepareP2168ItemRegistryToP2225(body, sha256, registry));
      prepared.body_ = std::move(registry.body);
      prepared.registry_ = std::move(registry.binding);
      prepared.publication_ = publication.registry_;
      break;
    }
    case 174:
      status = P2168BusinessCodecStatus(ConvertP2168SubChunkToP2225(body, prepared.body_));
      break;
    case 180:
      status = P2168BusinessCodecStatus(ConvertP2168DimensionDataToP2225(body, prepared.body_));
      break;
    default:
      return Status::Rejected;
  }
  if (status == Status::Converted) output = std::move(prepared);
  return status;
}

[[nodiscard]] inline P2168BackendBusinessStatus DispatchP2225BusinessToP2168(
    std::uint32_t id, std::string_view body, std::string& output,
    const P2225ToP2168ItemAccess* inventory = nullptr, std::uint64_t player_runtime_id = 0,
    const P2168LoadedBlockLookup& loaded_block = {}) {
  using Status = P2168BackendBusinessStatus;
  using Route = P2168BackendBusinessDisposition;
  switch (P2168BackendBusinessIngressRoute(id)) {
    case Route::Reject: return Status::Rejected;
    case Route::VerifiedPassThrough: break;
    case Route::Convert:
      if (id == 33) {
        const auto status = ConvertP2225OpenInventoryForP2168(body, player_runtime_id, output);
        return status == P2168BootstrapBodyStatus::Valid ? Status::Converted : detail::P2168BootstrapStatus(status);
      }
      if (!inventory) return Status::RegistryNotPublished;
      switch (id) {
        case 30: return detail::P2168BusinessCodecStatus(
            ConvertP2225InventoryTransactionToP2168(body, output, *inventory, loaded_block));
        case 31: return detail::P2168BusinessCodecStatus(ConvertP2225HotbarEquipmentToP2168(body, output, player_runtime_id, *inventory));
        case 144: return detail::P2168BusinessCodecStatus(
            ConvertP2225PlayerAuthInputToP2168(body, output, *inventory, loaded_block));
        case 147: return detail::P2168BusinessCodecStatus(ConvertP2225BasicStackRequestToP2168(body, output));
        default: return Status::Rejected;
      }
  }
  if (id == 77) {
    if (!ValidateP2225PlayerCommandForP2168(body)) return Status::Malformed;
  } else if (id == 175) {
    if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
    if (!ValidateP2225SubChunkRequestForP2168(body)) return Status::Malformed;
  } else {
    const auto status = detail::P2168BootstrapStatus(ValidateP2225BackendBootstrapIngressBodyForP2168(id, body));
    if (status != Status::VerifiedPassThrough) return status;
  }
  output = std::string(body);
  return Status::VerifiedPassThrough;
}

}  // namespace magicstar::packet_adapters
