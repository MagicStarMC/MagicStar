#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/BootstrapControl.h"
#include "MagicStar/PacketAdapters/P2193ActorToP2225.h"
#include "MagicStar/PacketAdapters/P2193AddItemActorToP2225.h"
#include "MagicStar/PacketAdapters/P2193AppearanceToP2225.h"
#include "MagicStar/PacketAdapters/P2193BackendActorUpdates.h"
#include "MagicStar/PacketAdapters/P2193BackendBootstrapBodies.h"
#include "MagicStar/PacketAdapters/P2193BackendInventoryFeedback.h"
#include "MagicStar/PacketAdapters/P2193BackendPresentationBodies.h"
#include "MagicStar/PacketAdapters/P2193BackendWorldEffects.h"
#include "MagicStar/PacketAdapters/P2193BackendWorldPlayBodies.h"
#include "MagicStar/PacketAdapters/P2193BlockUpdatesToP2225.h"
#include "MagicStar/PacketAdapters/P2193ChatCommands.h"
#include "MagicStar/PacketAdapters/P2193CraftingDataToP2225.h"
#include "MagicStar/PacketAdapters/P2193CreativeContentToP2225.h"
#include "MagicStar/PacketAdapters/P2193DimensionDataToP2225.h"
#include "MagicStar/PacketAdapters/P2193Gameplay.h"
#include "MagicStar/PacketAdapters/P2193InventoryToP2225.h"
#include "MagicStar/PacketAdapters/P2193ItemRegistryToP2225.h"
#include "MagicStar/PacketAdapters/P2193ItemToP2225.h"
#include "MagicStar/PacketAdapters/P2193LevelChunkToP2225.h"
#include "MagicStar/PacketAdapters/P2193PackControls.h"
#include "MagicStar/PacketAdapters/P2193SharedPlay.h"
#include "MagicStar/PacketAdapters/P2193StartGameToP2225.h"
#include "MagicStar/PacketAdapters/P2193SubChunkToP2225.h"
#include "MagicStar/PacketAdapters/P2193WorldUpdateBodiesToP2225.h"
#include "MagicStar/PacketAdapters/P2225InventoryTransactionToP2193.h"
#include "MagicStar/PacketAdapters/P2225MovementRequests.h"
#include "MagicStar/PacketAdapters/P2225PlayerAuthInputToP2193.h"
#include "MagicStar/PacketAdapters/P2225StackRequestToP2193.h"
#include "MagicStar/PacketAdapters/ResourcePackReader.h"

namespace magicstar::packet_adapters {

enum class P2193BackendBusinessDisposition { Convert, VerifiedPassThrough, Reject };

struct P2193BackendBusinessRoute {
  std::uint32_t id;
  std::string_view name;
  P2193BackendBusinessDisposition disposition = P2193BackendBusinessDisposition::Convert;
  bool requires_registry = false;
};

inline constexpr P2193BackendBusinessRoute kP2193BackendBusinessEgress[] = {
    {6, "ResourcePacksInfo", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {7, "ResourcePackStack", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {9, "Text", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {11, "StartGame"},
    {12, "AddPlayer", P2193BackendBusinessDisposition::Convert, true},
    {13, "AddActor"},
    {14, "RemoveActor", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {15, "AddItemActor", P2193BackendBusinessDisposition::Convert, true},
    {18, "MoveActorAbsolute", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {19, "MovePlayer", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {21, "UpdateBlock"},
    {25, "LevelEvent"},
    {27, "ActorEvent", P2193BackendBusinessDisposition::Convert, true},
    {28, "MobEffect", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {29, "UpdateAttributes", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {30, "InventoryTransaction", P2193BackendBusinessDisposition::Convert, true},
    {31, "MobEquipment", P2193BackendBusinessDisposition::Convert, true},
    {32, "MobArmorEquipment", P2193BackendBusinessDisposition::Convert, true},
    {36, "PlayerAction", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {39, "SetActorData", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {40, "SetActorMotion", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {41, "SetActorLink", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {42, "SetHealth", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {43, "SetSpawnPosition", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {44, "Animate"},
    {45, "Respawn", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {46, "ContainerOpen", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {47, "ContainerClose", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {48, "PlayerHotbar", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {49, "InventoryContent", P2193BackendBusinessDisposition::Convert, true},
    {50, "InventorySlot", P2193BackendBusinessDisposition::Convert, true},
    {52, "CraftingData", P2193BackendBusinessDisposition::Convert, true},
    {58, "LevelChunk"},
    {59, "SetCommandsEnabled", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {60, "SetDifficulty", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {61, "ChangeDimension", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {63, "PlayerList"},
    {70, "ChunkRadiusUpdated", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {72, "GameRulesChanged", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {76, "AvailableCommands", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {79, "CommandOutput", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {82, "ResourcePackDataInfo", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {83, "ResourcePackChunkData", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {88, "SetTitle", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {93, "PlayerSkin"},
    {110, "UpdateBlockSynced"},
    {111, "MoveActorDelta", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {115, "NetworkStackLatency", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {119, "AvailableActorIdentifiers", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {121, "NetworkChunkPublisherUpdate", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {122, "BiomeDefinitionList", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {123, "LevelSoundEvent", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {124, "LevelEventGeneric", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {142, "CompletedUsingItem", P2193BackendBusinessDisposition::Convert, true},
    {145, "CreativeContent", P2193BackendBusinessDisposition::Convert, true},
    {148, "ItemStackResponse", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {151, "UpdatePlayerGameType", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {160, "PlayerFog", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {161, "CorrectPlayerMovePrediction", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {162, "ItemRegistry"},
    {165, "SyncActorProperty", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {172, "UpdateSubChunkBlocks"},
    {174, "SubChunk"},
    {180, "DimensionData"},
    {187, "UpdateAbilities", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {188, "UpdateAdventureSettings", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {198, "CameraPresets", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {199, "UnlockedRecipes", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {302, "TrimData", P2193BackendBusinessDisposition::VerifiedPassThrough, true},
    {313, "JigsawStructureData", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {314, "CurrentStructureFeature", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {320, "CameraAimAssistPresets", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {326, "PlayerLocation", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {337, "VoxelShapes", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {338, "CameraSpline", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {341, "LocatorBar", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {344, "SyncWorldClocks", P2193BackendBusinessDisposition::VerifiedPassThrough},
};

// A route with embedded items always uses the consumer's published registry.
inline constexpr P2193BackendBusinessRoute kP2193BackendBusinessIngress[] = {
    {8, "ResourcePackClientResponse", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {9, "Text", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {30, "InventoryTransaction", P2193BackendBusinessDisposition::Convert, true},
    {31, "MobEquipment", P2193BackendBusinessDisposition::Convert, true},
    {33, "Interact", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {36, "PlayerAction", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {44, "Animate"},
    {45, "Respawn", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {47, "ContainerClose", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {48, "PlayerHotbar", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {69, "RequestChunkRadius", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {77, "CommandRequest", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {84, "ResourcePackChunkRequest", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {113, "SetLocalPlayerAsInitialized", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {115, "NetworkStackLatency", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {144, "PlayerAuthInput", P2193BackendBusinessDisposition::Convert, true},
    {147, "ItemStackRequest", P2193BackendBusinessDisposition::Convert, true},
    {175, "SubChunkRequest", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {312, "ServerboundLoadingScreen", P2193BackendBusinessDisposition::VerifiedPassThrough},
    {340, "ResourcePacksReadyForValidation", P2193BackendBusinessDisposition::VerifiedPassThrough},
};

namespace detail {

[[nodiscard]] constexpr P2193BackendBusinessRoute FindP2193BackendBusinessRoute(
    const auto& routes, std::uint32_t id) {
  for (const auto& route : routes) {
    if (route.id == id) return route;
  }
  return {id, {}, P2193BackendBusinessDisposition::Reject};
}

}  // namespace detail

[[nodiscard]] constexpr P2193BackendBusinessRoute P2193BackendBusinessEgressRoute(std::uint32_t id) {
  return detail::FindP2193BackendBusinessRoute(kP2193BackendBusinessEgress, id);
}

[[nodiscard]] constexpr P2193BackendBusinessRoute P2193BackendBusinessIngressRoute(std::uint32_t id) {
  return detail::FindP2193BackendBusinessRoute(kP2193BackendBusinessIngress, id);
}

enum class P2193BackendBusinessStatus {
  Converted,
  VerifiedPassThrough,
  Rejected,
  RegistryNotPublished,
  Malformed,
  Unsupported,
  TooLarge,
  UnsupportedWorld,
  UnsupportedPalette,
  CraftingNotPublished,
};

class P2193BackendBusinessPublication;

class P2193PreparedBusinessEgress {
 public:
  [[nodiscard]] std::string_view body() const { return body_; }

 private:
  friend class P2193BackendBusinessPublication;
  friend P2193BackendBusinessStatus DispatchP2193BusinessToP2225(
      std::uint32_t, std::string_view, const P2193BackendBusinessPublication&,
      P2193PreparedBusinessEgress&, P2193ToP2225RegistrySha256);

  std::string body_;
  std::shared_ptr<const P2193ToP2225ItemBinding> registry_;
  bool crafting_catalog_ = false;
};

// One publication per consumer. A successful native handoff can publish while
// another thread reads the registry snapshot for the same connection.
class P2193BackendBusinessPublication {
 public:
  P2193BackendBusinessPublication() = default;
  P2193BackendBusinessPublication(const P2193BackendBusinessPublication&) = delete;
  P2193BackendBusinessPublication& operator=(const P2193BackendBusinessPublication&) = delete;

  [[nodiscard]] std::shared_ptr<const P2193ToP2225ItemBinding> RegistrySnapshot() const {
    return registry_.load(std::memory_order_acquire);
  }

  [[nodiscard]] bool AcknowledgeRegistryDelivery(const P2193PreparedBusinessEgress& delivered) {
    if (!delivered.registry_) return false;
    // Every prepared registry has the same canonical contents. Keep existing snapshots stable.
    std::shared_ptr<const P2193ToP2225ItemBinding> unpublished;
    (void)registry_.compare_exchange_strong(unpublished, delivered.registry_,
                                            std::memory_order_release, std::memory_order_relaxed);
    return true;
  }

  [[nodiscard]] bool CraftingPublished() const {
    return crafting_published_.load(std::memory_order_acquire);
  }

  [[nodiscard]] bool AcknowledgeCraftingDelivery(const P2193PreparedBusinessEgress& delivered) {
    if (!delivered.crafting_catalog_ || !RegistrySnapshot()) return false;
    crafting_published_.store(true, std::memory_order_release);
    return true;
  }

 private:
  std::atomic<std::shared_ptr<const P2193ToP2225ItemBinding>> registry_;
  std::atomic<bool> crafting_published_{false};
};

namespace detail {

inline constexpr std::int32_t kP2193DimensionChangeAck = 14;

template <typename CodecStatus>
[[nodiscard]] constexpr P2193BackendBusinessStatus P2193BusinessCodecStatus(CodecStatus status) {
  using Business = P2193BackendBusinessStatus;
  if (status == CodecStatus::Converted) return Business::Converted;
  if (status == CodecStatus::Malformed) return Business::Malformed;
  if (status == CodecStatus::TooLarge) return Business::TooLarge;
  return Business::Unsupported;
}

[[nodiscard]] constexpr P2193BackendBusinessStatus P2193BusinessCodecStatus(StartGameConversionStatus status) {
  using Business = P2193BackendBusinessStatus;
  switch (status) {
    case StartGameConversionStatus::Converted: return Business::Converted;
    case StartGameConversionStatus::InvalidCanonicalBody: return Business::Malformed;
    case StartGameConversionStatus::UnsupportedWorld: return Business::UnsupportedWorld;
    case StartGameConversionStatus::CapacityExceeded: return Business::TooLarge;
    case StartGameConversionStatus::UnsupportedPalette: return Business::UnsupportedPalette;
  }
  return Business::Unsupported;
}

[[nodiscard]] constexpr P2193BackendBusinessStatus P2193BusinessCodecStatus(P2168PlayerSkinStatus status) {
  using Business = P2193BackendBusinessStatus;
  switch (status) {
    case P2168PlayerSkinStatus::kConverted: return Business::Converted;
    case P2168PlayerSkinStatus::kMalformed: return Business::Malformed;
    case P2168PlayerSkinStatus::kTooLarge: return Business::TooLarge;
  }
  return Business::Unsupported;
}

[[nodiscard]] constexpr P2193BackendBusinessStatus P2193BusinessCodecStatus(LegacyLevelEventStatus status) {
  using Business = P2193BackendBusinessStatus;
  switch (status) {
    case LegacyLevelEventStatus::kValidated: return Business::Converted;
    case LegacyLevelEventStatus::kMalformed: return Business::Malformed;
    case LegacyLevelEventStatus::kTooLarge: return Business::TooLarge;
    case LegacyLevelEventStatus::kOmitted:
    case LegacyLevelEventStatus::kUnsupported: return Business::Unsupported;
  }
  return Business::Unsupported;
}

[[nodiscard]] constexpr P2193BackendBusinessStatus P2193SharedBodyStatus(bool valid) {
  return valid ? P2193BackendBusinessStatus::VerifiedPassThrough : P2193BackendBusinessStatus::Malformed;
}

template <typename CodecStatus>
[[nodiscard]] constexpr P2193BackendBusinessStatus P2193SharedCodecStatus(CodecStatus status) {
  using Status = P2193BackendBusinessStatus;
  const auto mapped = P2193BusinessCodecStatus(status);
  return mapped == Status::Converted ? Status::VerifiedPassThrough : mapped;
}

[[nodiscard]] inline P2193BackendBusinessStatus ValidateP2193BusinessEgressBody(
    std::uint32_t id, std::string_view body, P2193ToP2225RegistrySha256 sha256,
    const P2193ToP2225ItemBinding* registry) {
  using Status = P2193BackendBusinessStatus;
  switch (id) {
    case 6:
    case 7:
      if (body.size() > kResourcePackBodyBudget) return Status::TooLarge;
      return P2193SharedBodyStatus(id == 6 ? ReadResourcePacksInfo(body).has_value() : ReadResourcePackStack(body));
    case 9:
      if (body.size() > kAvailableCommandsBodyBudget) return Status::TooLarge;
      return P2193SharedBodyStatus(ReadText(body, TextLayout::Fixed2225).has_value());
    case 14:
    case 18:
    case 19:
    case 29:
    case 43:
    case 70:
      switch (ValidateP2193WorldUpdateBodyForP2225(id, body)) {
        case P2193WorldUpdateReadStatus::Valid: return Status::VerifiedPassThrough;
        case P2193WorldUpdateReadStatus::Malformed: return Status::Malformed;
        case P2193WorldUpdateReadStatus::Unsupported: return Status::Unsupported;
        case P2193WorldUpdateReadStatus::TooLarge: return Status::TooLarge;
      }
      return Status::Unsupported;
    case 36: {
      const auto action = ReadP2225PlayerActionBody(body);
      return P2193SharedBodyStatus(action && action->runtime_id != 0 && action->action == kP2193DimensionChangeAck);
    }
    case 39: return P2193SharedCodecStatus(ValidateP2193SetActorDataForP2225(body));
    case 40: return P2193SharedCodecStatus(ValidateP2193SetActorMotionForP2225(body));
    case 41:
    case 42:
    case 88:
    case 123:
    case 326:
    case 341:
      if (body.size() > kP2193BackendWorldEffectsBodyBudget) return Status::TooLarge;
      return P2193SharedBodyStatus(ValidateP2193BackendWorldEffectsEgressBody(id, body));
    case 45: {
      const auto respawn = ReadBootstrapRespawn(body);
      return P2193SharedBodyStatus(respawn && respawn->state <= 1);
    }
    case 28:
    case 46:
    case 47:
    case 151: return P2193SharedBodyStatus(ValidateP2193SharedPlayNotification(id, body));
    case 48:
    case 72:
    case 160:
    case 314:
      if (body.size() > kP2193WorldPlayBodyBudget) return Status::TooLarge;
      return P2193SharedBodyStatus(ValidateP2193BackendWorldPlayEgressBody(id, body));
    case 76:
      if (body.size() > kAvailableCommandsBodyBudget) return Status::TooLarge;
      return P2193SharedBodyStatus(ValidateP2193CommandCatalog(body));
    case 79:
      if (body.size() > kAvailableCommandsBodyBudget) return Status::TooLarge;
      return P2193SharedBodyStatus(ValidateP2193CommandOutput(body));
    case 111: return P2193SharedCodecStatus(ValidateP2193MoveActorDeltaForP2225(body));
    case 59:
    case 60:
    case 61:
    case 82:
    case 83:
    case 115:
    case 119:
    case 121:
    case 124:
    case 165:
    case 187:
    case 188:
    case 313:
    case 337:
    case 344: return P2193SharedBodyStatus(ValidateP2193BackendBootstrapEgressBody(id, body));
    case 122:
      // The native vanilla bodies in 26.51 and 26.60 are byte-identical.
      if (body.size() > 7667) return Status::TooLarge;
      if (body.size() != 7667) return Status::Malformed;
      return sha256 && sha256(body) == "6c444ef1401a2a7f0dcd1de4eb744b9235b8bd578035f626562e48f732a0fb69"
                 ? Status::VerifiedPassThrough : Status::Unsupported;
    case 148: return P2193SharedCodecStatus(ValidateP2225StackResponseForP2193(body));
    case 161: return P2193SharedCodecStatus(ValidateP2193CorrectPlayerMovePredictionForP2225(body));
    case 199: return P2193SharedCodecStatus(ValidateP2193RecipeUnlocksForP2225(body));
    case 198:
    case 320:
    case 338:
      if (body.size() > kP2193BackendCameraBodyBudget) return Status::TooLarge;
      return P2193SharedBodyStatus(ValidateP2193BackendPresentationEgressBody(id, body));
    case 302:
      if (body.size() > kP2193BackendTrimDataBodyBudget) return Status::TooLarge;
      return P2193SharedBodyStatus(ValidateP2193BackendTrimDataEgressBody(body, *registry));
    default: return Status::Rejected;
  }
}

[[nodiscard]] inline P2193BackendBusinessStatus ValidateP2225BusinessIngressBody(
    std::uint32_t id, std::string_view body) {
  using Status = P2193BackendBusinessStatus;
  switch (id) {
    case 8:
      if (body.size() > kResourcePackBodyBudget) return Status::TooLarge;
      return P2193SharedBodyStatus(ReadResourcePackResponse(body).has_value());
    case 9:
    case 77: return P2193SharedBodyStatus(ValidateP2193ChatCommandRequest(id, body));
    case 33:
    case 69: {
      if (body.size() >= kBootstrapControlFrameBudget) return Status::TooLarge;
      std::string frame(1, static_cast<char>(id));
      frame.append(body);
      BootstrapControlFrame parsed;
      switch (InspectBootstrapControlFrame(frame, parsed)) {
        case BootstrapControlStatus::kValidated: return Status::VerifiedPassThrough;
        case BootstrapControlStatus::kMalformed: return Status::Malformed;
        case BootstrapControlStatus::kUnsupported: return Status::Unsupported;
        case BootstrapControlStatus::kTooLarge: return Status::TooLarge;
      }
      return Status::Unsupported;
    }
    case 36: {
      const auto action = ReadP2225PlayerActionBody(body);
      return P2193SharedBodyStatus(action && action->runtime_id != 0 && action->clientAction());
    }
    case 45: {
      const auto respawn = ReadBootstrapRespawn(body);
      return P2193SharedBodyStatus(respawn && respawn->state == 2 && respawn->player_runtime_id != 0);
    }
    case 47: return P2193SharedBodyStatus(ValidateP2193ContainerClose(body));
    case 48: return P2193SharedBodyStatus(ValidateP2193BackendWorldPlayIngressBody(id, body));
    case 84:
    case 113:
    case 115:
    case 312: return P2193SharedBodyStatus(ValidateP2193BackendBootstrapIngressBody(id, body));
    case 175:
      if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
      return P2193SharedBodyStatus(ValidateP2225SubChunkRequestForP2193(body));
    case 340: return P2193SharedBodyStatus(ValidateP2193PackControlRequest(id, body));
    default: return Status::Rejected;
  }
}

[[nodiscard]] inline P2193BackendBusinessStatus ConvertP2193BusinessEgressBody(
    std::uint32_t id, std::string_view body, std::string& converted,
    const P2193ToP2225ItemBinding* registry) {
  switch (id) {
    case 11: return P2193BusinessCodecStatus(ConvertP2193StartGameToP2225(body, converted));
    case 12: return P2193BusinessCodecStatus(ConvertP2193AddPlayerToP2225(body, converted, *registry));
    case 13: return P2193BusinessCodecStatus(ConvertP2193AddActorToP2225(body, converted));
    case 15: return P2193BusinessCodecStatus(ConvertP2193AddItemActorToP2225(body, converted, *registry));
    case 21:
    case 110:
    case 172: return P2193BusinessCodecStatus(ConvertP2193BlockUpdateToP2225(id, body, converted));
    case 25: return P2193BusinessCodecStatus(ConvertP2193BackendLevelEventToP2225(body, converted));
    case 27: return P2193BusinessCodecStatus(ConvertP2193BackendActorEventToP2225(body, converted, *registry));
    case 30: return P2193BusinessCodecStatus(ConvertP2193InventoryTransactionToP2225(body, converted, *registry));
    case 31: return P2193BusinessCodecStatus(ConvertP2193MobEquipmentToP2225(body, converted, *registry));
    case 32: return P2193BusinessCodecStatus(ConvertP2193MobArmorEquipmentToP2225(body, converted, *registry));
    case 44: return P2193BusinessCodecStatus(ConvertP2193AnimateToP2225(body, converted));
    case 49: return P2193BusinessCodecStatus(ConvertP2193InventoryContentToP2225(body, converted, *registry));
    case 50: return P2193BusinessCodecStatus(ConvertP2193InventorySlotToP2225(body, converted, *registry));
    case 52: return P2193BusinessCodecStatus(ConvertP2193CraftingDataToP2225(body, converted, *registry));
    case 58: return P2193BusinessCodecStatus(ConvertP2193LevelChunkToP2225WithPinnedTerrain(body, converted));
    case 63: return P2193BusinessCodecStatus(ConvertP2193PlayerListToP2225(body, converted));
    case 93: return P2193BusinessCodecStatus(ConvertP2193PlayerSkinToP2225(body, converted));
    case 142: return P2193BusinessCodecStatus(ConvertP2193CompletedUsingItemToP2225(body, converted, *registry));
    case 145: return P2193BusinessCodecStatus(ConvertP2193CreativeContentToP2225(body, converted, *registry));
    case 174: return P2193BusinessCodecStatus(ConvertP2193SubChunkToP2225(body, converted));
    case 180: return P2193BusinessCodecStatus(ConvertP2193DimensionDataToP2225(body, converted));
    default: return P2193BackendBusinessStatus::Rejected;
  }
}

}  // namespace detail

[[nodiscard]] inline P2193BackendBusinessStatus DispatchP2193BusinessToP2225(
    std::uint32_t id, std::string_view body, const P2193BackendBusinessPublication& publication,
    P2193PreparedBusinessEgress& output, P2193ToP2225RegistrySha256 sha256 = nullptr) {
  using Status = P2193BackendBusinessStatus;
  using Disposition = P2193BackendBusinessDisposition;
  const auto route = P2193BackendBusinessEgressRoute(id);
  if (route.disposition == Disposition::Reject) return Status::Rejected;
  const auto registry = route.requires_registry ? publication.RegistrySnapshot() : nullptr;
  if (route.requires_registry && !registry) return Status::RegistryNotPublished;
  // The projected recipe directory keeps every source recipe name and handle.
  if (id == 199 && !publication.CraftingPublished()) return Status::CraftingNotPublished;

  P2193PreparedBusinessEgress prepared;
  if (route.disposition == Disposition::VerifiedPassThrough) {
    const auto status = detail::ValidateP2193BusinessEgressBody(id, body, sha256, registry.get());
    if (status != Status::VerifiedPassThrough) return status;
    prepared.body_.assign(body);
    output = std::move(prepared);
    return status;
  }
  if (id == 162) {
    P2193PreparedItemRegistryToP2225 projected;
    const auto status = detail::P2193BusinessCodecStatus(PrepareP2193ItemRegistryToP2225(body, sha256, projected));
    if (status != Status::Converted) return status;
    prepared.body_ = std::move(projected.body);
    prepared.registry_ = std::move(projected.binding);
  } else {
    const auto status = detail::ConvertP2193BusinessEgressBody(id, body, prepared.body_, registry.get());
    if (status != Status::Converted) return status;
    prepared.crafting_catalog_ = id == 52;
  }
  output = std::move(prepared);
  return Status::Converted;
}

using P2193BusinessBlockResolver = decltype(P2225ToP2193TransactionAccess::block);

[[nodiscard]] inline P2193BackendBusinessStatus DispatchP2225BusinessToP2193(
    std::uint32_t id, std::string_view body, const P2193BackendBusinessPublication& publication,
    std::string& output, P2193NumericItemResolver resolve_item = nullptr,
    const P2193BusinessBlockResolver& resolve_block = {}, std::uint64_t player_runtime_id = 0) {
  using Disposition = P2193BackendBusinessDisposition;
  using Status = P2193BackendBusinessStatus;
  const auto route = P2193BackendBusinessIngressRoute(id);
  if (route.disposition == Disposition::Reject) return Status::Rejected;
  if (route.disposition == Disposition::VerifiedPassThrough) {
    const auto status = detail::ValidateP2225BusinessIngressBody(id, body);
    if (status != Status::VerifiedPassThrough) return status;
    output = std::string(body);
    return status;
  }
  if (id == 44) return detail::P2193BusinessCodecStatus(ConvertP2225AnimateToP2193(body, output));

  const auto registry = publication.RegistrySnapshot();
  if (!registry) return Status::RegistryNotPublished;
  const P2225ToP2193ItemAccess item{*registry, resolve_item};
  if (id == 31) return detail::P2193BusinessCodecStatus(ConvertP2225MobEquipmentToP2193(body, output, player_runtime_id, item));
  if (id == 147) return detail::P2193BusinessCodecStatus(ConvertP2225StackRequestToP2193(body, output, item));

  const P2225ToP2193TransactionAccess access{item, resolve_block};
  switch (id) {
    case 30: return detail::P2193BusinessCodecStatus(ConvertP2225InventoryTransactionToP2193(body, output, access));
    case 144: return detail::P2193BusinessCodecStatus(ConvertP2225PlayerAuthInputToP2193(body, output, access));
    default: return Status::Rejected;
  }
}

}  // namespace magicstar::packet_adapters
