#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/BiomeDefinitionsReader.h"
#include "MagicStar/PacketAdapters/BootstrapControl.h"
#include "MagicStar/PacketAdapters/ChunkViewControlsForP2225.h"
#include "MagicStar/PacketAdapters/P1001ActorForP2225.h"
#include "MagicStar/PacketAdapters/P1001ActorIdentifiersToP2225.h"
#include "MagicStar/PacketAdapters/P1001AddItemActorToP2225.h"
#include "MagicStar/PacketAdapters/P1001AddPlayerToP2225.h"
#include "MagicStar/PacketAdapters/P1001AvailableCommandsToP2225.h"
#include "MagicStar/PacketAdapters/P1001CraftingDataToP2225.h"
#include "MagicStar/PacketAdapters/P1001CreativeContentToP2225.h"
#include "MagicStar/PacketAdapters/P1001CreativeTake.h"
#include "MagicStar/PacketAdapters/P1001DimensionDataToP2225.h"
#include "MagicStar/PacketAdapters/P1001InventoryToP2225.h"
#include "MagicStar/PacketAdapters/P1001InventoryUse.h"
#include "MagicStar/PacketAdapters/P1001ItemRegistryToP2225.h"
#include "MagicStar/PacketAdapters/P1001PersonalInventoryPackets.h"
#include "MagicStar/PacketAdapters/P1001PersonalInventoryStack.h"
#include "MagicStar/PacketAdapters/P1001PlayerAppearanceForP2225.h"
#include "MagicStar/PacketAdapters/P1001PlayerCommands.h"
#include "MagicStar/PacketAdapters/P1001PlayerSpawnAndInput.h"
#include "MagicStar/PacketAdapters/P1001PlayerStateForP2225.h"
#include "MagicStar/PacketAdapters/P1001StartGameToP2225.h"
#include "MagicStar/PacketAdapters/P1001TerrainToP2225.h"
#include "MagicStar/PacketAdapters/P1001VanillaPacks.h"
#include "MagicStar/PacketAdapters/P1001WorkbenchCraft.h"
#include "MagicStar/PacketAdapters/P2225BlockUpdateConversion.h"
#include "MagicStar/PacketAdapters/P2225ChunkConversion.h"
#include "MagicStar/PacketAdapters/P2225Disconnect.h"
#include "MagicStar/PacketAdapters/ReferenceBootstrapCodec.h"

namespace magicstar::packet_adapters {

enum class P1001BackendDispatchStatus { Converted, Malformed, Unsupported, TooLarge, Rejected };

namespace p1001_backend {
inline constexpr std::uint32_t kBackendProtocol = 1001;
inline constexpr std::uint32_t kClientProtocol = 2225;
inline constexpr std::uint32_t kLogin = 1;
inline constexpr std::uint32_t kServerHandshake = 3;
inline constexpr std::uint32_t kClientHandshake = 4;
inline constexpr std::uint32_t kDisconnect = 5;
inline constexpr std::int32_t kLastDisconnectReason = 141;
inline constexpr std::uint32_t kPackInfo = 6;
inline constexpr std::uint32_t kPackStack = 7;
inline constexpr std::uint32_t kPackResponse = 8;
inline constexpr std::uint32_t kStartGame = 11;
inline constexpr std::uint32_t kRespawn = 45;
inline constexpr std::uint32_t kInventoryContent = 49;
inline constexpr std::uint32_t kInventorySlot = 50;
inline constexpr std::uint32_t kCraftingData = 52;
inline constexpr std::uint32_t kLevelChunk = 58;
inline constexpr std::uint32_t kSetCommandsEnabled = 59;
inline constexpr std::uint32_t kAvailableCommands = 76;
inline constexpr std::uint32_t kCommandRequest = 77;
inline constexpr std::uint32_t kCommandOutput = 79;
inline constexpr std::uint32_t kNetworkStackLatency = 115;
inline constexpr std::uint32_t kAvailableActorIdentifiers = 119;
inline constexpr std::uint32_t kBiomeDefinitionList = 122;
inline constexpr std::uint32_t kClientCacheStatus = 129;
inline constexpr std::uint32_t kNetworkSettings = 143;
inline constexpr std::uint32_t kCreativeContent = 145;
inline constexpr std::uint32_t kItemRegistry = 162;
inline constexpr std::uint32_t kSubChunk = 174;
inline constexpr std::uint32_t kSubChunkRequest = 175;
inline constexpr std::uint32_t kDimensionData = 180;
inline constexpr std::uint32_t kServerboundLoadingScreen = 312;
inline constexpr std::uint32_t kResourcePacksReadyForValidation = 340;
inline constexpr std::size_t kPrimaryIngressFrameBudget = kP2225InventoryBodyBudget;

[[nodiscard]] constexpr bool IsInitialIngressControl(std::uint32_t packet_id) {
  return packet_id == kClientCacheStatus || packet_id == kServerboundLoadingScreen ||
         packet_id == kResourcePacksReadyForValidation;
}
}  // namespace p1001_backend

struct P1001ReferenceWorldAssets {
  std::uint64_t source_start_game_checksum;
  std::string_view client_start_game_definitions;
  std::string_view client_item_registry;
  P1001ToP2225RegistryPins registry_pins;
  const P1001ExactBlockProjection* exact_blocks = nullptr;
  std::string_view client_actor_identifiers{};
};

struct P1001PreparedBackendEgress {
  std::string body;
  std::shared_ptr<const P1001ToP2225ItemBinding> registry_binding;
  std::uint64_t start_game_runtime_id = 0;
  std::uint64_t initial_respawn_runtime_id = 0;
  std::uint64_t repositioned_player = 0;
  std::optional<P1001ContainerOpening> container_open;
  std::optional<P1001ContainerClosing> container_close;
  std::optional<P1001InventoryUpdateAddress> inventory_update;
  std::optional<P1001PlayerRosterUpdate> player_roster;
  std::optional<P1001PlayerUuid> roster_player;
  std::shared_ptr<const P1001CreativeCatalog> creative_catalog;
  std::shared_ptr<const P1001WorkbenchCatalog> workbench_catalog;
};

enum class P1001InitialLoadingEvent : std::int32_t { Start = 1, End = 2 };
enum class P1001InitialRespawnState : std::uint8_t { ReadyToSpawn = 1, ClientReadyToSpawn = 2 };

struct P1001PreparedBackendIngress {
  std::string body;
  std::optional<P1001VanillaPackResponse> pack_response;
  std::optional<P1001InitialLoadingEvent> initial_loading_event;
  std::uint64_t local_player_runtime_id = 0;
  std::optional<P1001ContainerClosing> container_close;
  std::optional<P1001WorldContainerRequest> world_container_open;
  std::optional<P1001MiningProgress> mining_update;
  bool creative_take = false;
  bool workbench_craft = false;
};

namespace detail {

enum class P1001NativeControl { Settings, Challenge, LoginSuccess, LoginFailure, Disconnect };

// Protocols 1001 and 2225 both encode a little-endian int64 and one boolean.
// Preserve all timestamp bits; clients may use the field as an opaque nonce.
[[nodiscard]] inline bool ValidateP1001NetworkStackLatency(std::string_view body) {
  return body.size() == 9 && static_cast<std::uint8_t>(body.back()) <= 1;
}

[[nodiscard]] inline P1001BackendDispatchStatus ReadP1001NativeControl(
    std::uint32_t packet_id, std::string_view body, P1001NativeControl& control) {
  using Status = P1001BackendDispatchStatus;
  using namespace p1001_backend;
  if (body.size() > kBootstrapControlFrameBudget) return Status::TooLarge;
  const auto bytes = std::span(reinterpret_cast<const std::uint8_t*>(body.data()), body.size());
  switch (packet_id) {
    case kDisconnect:
      // Bound by the native SDK enum; protocol 2225 appends more reasons.
      if (!ValidateNativeDisconnectBody(body, kLastDisconnectReason)) return Status::Malformed;
      control = P1001NativeControl::Disconnect;
      return Status::Converted;
    case kNetworkSettings:
      if (!decodeNetworkSettingsBody(bytes).valid()) return Status::Malformed;
      control = P1001NativeControl::Settings;
      return Status::Converted;
    case kServerHandshake: {
      std::size_t offset = 0;
      const auto length = wire::readVarUInt<std::uint32_t>(body, offset);
      if (!length || *length == 0 || *length != body.size() - offset) return Status::Malformed;
      control = P1001NativeControl::Challenge;
      return Status::Converted;
    }
    case kPlayStatus: {
      const auto status = decodePlayStatusBody(bytes);
      if (!status.valid()) return body.size() == 4 ? Status::Unsupported : Status::Malformed;
      if (status.value->status == 3) return Status::Unsupported;
      control = status.value->status == 0 ? P1001NativeControl::LoginSuccess : P1001NativeControl::LoginFailure;
      return Status::Converted;
    }
    default:
      return Status::Rejected;
  }
}

struct P1001PrimaryIngressHeader {
  std::uint32_t packet_id;
  std::size_t body_offset;
};

[[nodiscard]] inline std::optional<P1001PrimaryIngressHeader> ReadP1001PrimaryIngressHeader(
    std::string_view frame) {
  std::size_t offset = 0;
  const auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
  if (!header || *header == 0 || *header > 0x3ffU) return std::nullopt;
  return P1001PrimaryIngressHeader{*header, offset};
}

template <class CodecStatus>
[[nodiscard]] constexpr P1001BackendDispatchStatus P1001DispatchStatus(CodecStatus status) {
  using Status = P1001BackendDispatchStatus;
  switch (status) {
    case CodecStatus::Converted: return Status::Converted;
    case CodecStatus::Malformed: return Status::Malformed;
    case CodecStatus::Unsupported: return Status::Unsupported;
    case CodecStatus::TooLarge: return Status::TooLarge;
  }
  return Status::Rejected;
}

[[nodiscard]] inline P1001BackendDispatchStatus PrepareP1001ReferenceStartGame(
    std::string_view body, const P1001ReferenceWorldAssets& assets,
    P1001PreparedBackendEgress& prepared) {
  using Status = P1001BackendDispatchStatus;
  switch (ConvertP1001ReferenceStartGameToP2225(
      body, assets.source_start_game_checksum, assets.client_start_game_definitions, prepared.body)) {
    case StartGameConversionStatus::Converted: break;
    case StartGameConversionStatus::InvalidCanonicalBody: return Status::Malformed;
    case StartGameConversionStatus::UnsupportedPalette:
    case StartGameConversionStatus::UnsupportedWorld: return Status::Unsupported;
    case StartGameConversionStatus::CapacityExceeded: return Status::TooLarge;
  }
  StartGameCursor prefix(body);
  (void)prefix.signed64();
  prepared.start_game_runtime_id = prefix.var64();
  if (!prefix.valid()) return Status::Malformed;
  if (prepared.start_game_runtime_id == 0) return Status::Rejected;
  return Status::Converted;
}

}  // namespace detail

// The StartGame source layout is the independently tested 1001 reference
// layout. Native 26.32.2 pins and a native layout check are prerequisites to
// using this dispatch from a native session.
template <class ProjectBlock>
[[nodiscard]] P1001BackendDispatchStatus DispatchP1001ReferenceToP2225(
    std::uint32_t packet_id, std::string_view body, const P1001ReferenceWorldAssets& assets,
    ProjectBlock&& project_block, P1001PreparedBackendEgress& output,
    const P1001ToP2225ItemBinding* registry_binding = nullptr,
    P1001StackSlotScope stack_scope = P1001StackSlotScope::PlayerInventory) {
  using Status = P1001BackendDispatchStatus;
  using detail::P1001DispatchStatus;
  using namespace p1001_backend;
  P1001PreparedBackendEgress prepared;
  Status status = Status::Converted;
  switch (packet_id) {
    case kPlayStatus:
      status = P1001DispatchStatus(ValidateP1001PlayerSpawnForP2225(body));
      if (status == Status::Converted) prepared.body = body;
      break;
    case kNetworkStackLatency:
      if (!detail::ValidateP1001NetworkStackLatency(body)) return Status::Malformed;
      prepared.body = body;
      break;
    case kPackInfo:
      if (body.size() > kResourcePackBodyBudget) return Status::TooLarge;
      if (!ConvertP1001VanillaPackInfoToP2225(body, prepared.body)) return Status::Rejected;
      break;
    case kPackStack:
      if (body.size() > kResourcePackBodyBudget) return Status::TooLarge;
      if (!ValidateP1001VanillaPackStackForP2225(body)) return Status::Rejected;
      prepared.body = body;
      break;
    case kStartGame:
      status = detail::PrepareP1001ReferenceStartGame(body, assets, prepared);
      break;
    case kSetCommandsEnabled:
      if (body.size() != 1 || static_cast<std::uint8_t>(body.front()) > 1) return Status::Malformed;
      prepared.body = body;
      break;
    case kAvailableCommands:
      status = P1001DispatchStatus(ConvertP1001AvailableCommandsToP2225(body, prepared.body));
      break;
    case kCommandOutput:
      status = P1001DispatchStatus(detail::ValidateP1001CommandOutputForP2225(body));
      if (status == Status::Converted) prepared.body = body;
      break;
    case kAvailableActorIdentifiers:
      status = P1001DispatchStatus(
          ConvertP1001ActorIdentifiersToP2225(body, assets.client_actor_identifiers, prepared.body));
      break;
    case kBiomeDefinitionList:
      switch (ValidateNameBoundBiomeDefinitions(body)) {
        case BiomeDefinitionsReadStatus::Valid: prepared.body = body; break;
        case BiomeDefinitionsReadStatus::Malformed: return Status::Malformed;
        case BiomeDefinitionsReadStatus::Unsupported: return Status::Unsupported;
        case BiomeDefinitionsReadStatus::TooLarge: return Status::TooLarge;
      }
      break;
    case kRespawn: {
      const auto respawn = ReadBootstrapRespawn(body);
      if (!respawn) return Status::Malformed;
      if (respawn->state != static_cast<std::uint8_t>(P1001InitialRespawnState::ReadyToSpawn))
        return Status::Unsupported;
      prepared.initial_respawn_runtime_id = respawn->player_runtime_id;
      prepared.body = body;
      break;
    }
    case kPlayerList:
      status = P1001DispatchStatus(ConvertP1001ReferencePlayerListToP2225(
          body, prepared.body, prepared.player_roster.emplace()));
      break;
    case kPlayerSkin:
      status = P1001DispatchStatus(ConvertP1001ReferencePlayerSkinToP2225(
          body, prepared.body, prepared.roster_player.emplace()));
      break;
    case kAddPlayer:
      if (!registry_binding) return Status::Rejected;
      status = P1001DispatchStatus(ConvertP1001ReferenceAddPlayerToP2225(
          body, prepared.body, *registry_binding, prepared.roster_player.emplace(), assets.exact_blocks));
      break;
    case kAddActor:
      status = P1001DispatchStatus(ConvertP1001AddActorToP2225(body, prepared.body));
      break;
    case kRemoveActor:
      status = P1001DispatchStatus(ConvertP1001RemoveActorToP2225(body, prepared.body));
      break;
    case kAddItemActor:
      if (!registry_binding) return Status::Rejected;
      status = P1001DispatchStatus(ConvertP1001AddItemActorToP2225(
          body, prepared.body, *registry_binding, assets.exact_blocks));
      break;
    case kTakeItemActor:
      status = P1001DispatchStatus(ConvertP1001TakeItemActorToP2225(body, prepared.body));
      break;
    case kMoveAbsoluteActor:
      status = P1001DispatchStatus(ConvertP1001AbsoluteActorMotionToP2225(body, prepared.body));
      break;
    case kSetActorData:
      status = P1001DispatchStatus(ConvertP1001ActorDataToP2225(body, prepared.body));
      break;
    case kMoveDeltaActor:
      status = P1001DispatchStatus(ConvertP1001DeltaActorMotionToP2225(body, prepared.body));
      break;
    case kMovePlayer:
      status = P1001DispatchStatus(
          detail::ProjectP1001MovePlayer(body, prepared.body, &prepared.repositioned_player));
      break;
    case kCorrectPlayerMovePrediction:
      status = P1001DispatchStatus(detail::ValidateP1001PlayerCorrection(body));
      if (status == Status::Converted) prepared.body = body;
      break;
    case kUpdateAttributes:
    case kSetHealth:
      if (body.size() > kVitalsBodyBudget) return Status::TooLarge;
      if (!detail::ValidateP1001SharedVitals(packet_id, body)) return Status::Malformed;
      prepared.body = body;
      break;
    case kContainerOpen:
      status = P1001DispatchStatus(ReadP1001ContainerOpenForP2225(body, prepared.container_open.emplace()));
      if (status == Status::Converted) prepared.body = body;
      break;
    case kContainerClose:
      status = P1001DispatchStatus(ReadP1001ContainerCloseForP2225(body, prepared.container_close.emplace()));
      if (status == Status::Converted) prepared.body = body;
      break;
    case kItemStackResponse:
      status = P1001DispatchStatus(ConvertP1001PersonalStackResponseToP2225(body, prepared.body, stack_scope));
      break;
    case kInventoryTransaction:
      if (!registry_binding) return Status::Rejected;
      status = P1001DispatchStatus(ConvertP1001MainHandConsumeToP2225(
          body, prepared.body, *registry_binding, assets.exact_blocks));
      break;
    case kMobEquipment:
      if (!registry_binding) return Status::Rejected;
      status = P1001DispatchStatus(ConvertP1001MainHandEquipmentToP2225(
          body, prepared.body, *registry_binding, assets.exact_blocks));
      break;
    case kInventoryContent:
      if (!registry_binding) return Status::Rejected;
      status = P1001DispatchStatus(ConvertP1001InventoryContentToP2225(
          body, prepared.body, *registry_binding, &prepared.inventory_update.emplace(), assets.exact_blocks));
      break;
    case kInventorySlot:
      if (!registry_binding) return Status::Rejected;
      status = P1001DispatchStatus(ConvertP1001InventorySlotToP2225(
          body, prepared.body, *registry_binding, &prepared.inventory_update.emplace(), assets.exact_blocks));
      break;
    case kCraftingData: {
      if (!registry_binding) return Status::Rejected;
      P1001PreparedCraftingData crafting;
      status = P1001DispatchStatus(PrepareP1001CraftingDataToP2225(
          body, crafting, *registry_binding, assets.exact_blocks));
      prepared.body = std::move(crafting.body);
      prepared.workbench_catalog = std::move(crafting.workbench_catalog);
      break;
    }
    case kCreativeContent: {
      if (!registry_binding) return Status::Rejected;
      P1001PreparedCreativeContent creative;
      status = P1001DispatchStatus(PrepareP1001CreativeContentToP2225(
          body, creative, *registry_binding, assets.exact_blocks));
      prepared.body = std::move(creative.body);
      prepared.creative_catalog = std::move(creative.catalog);
      break;
    }
    case kItemRegistry: {
      P1001PreparedItemRegistryToP2225 registry;
      status = P1001DispatchStatus(
          PrepareP1001ItemRegistryToP2225(body, assets.client_item_registry, assets.registry_pins, registry));
      prepared.body = std::move(registry.body);
      prepared.registry_binding = std::move(registry.binding);
      break;
    }
    case kDimensionData:
      status = P1001DispatchStatus(ConvertP1001DimensionDataToP2225(body, prepared.body));
      break;
    case kChunkRadiusUpdatedPacket:
      if (!ValidateSharedChunkRadiusUpdated(body)) return Status::Malformed;
      prepared.body = body;
      break;
    case kNetworkChunkPublisherUpdatePacket:
      status = P1001DispatchStatus(ForwardLegacyChunkPublisherUpdateToP2225(body, prepared.body));
      break;
    case kUpdateBlockPacket:
    case kUpdateBlockSyncedPacket:
    case kUpdateSubChunkBlocksPacket:
      status = P1001DispatchStatus(
          detail::ConvertBlockUpdate(packet_id, body, std::forward<ProjectBlock>(project_block), prepared.body));
      break;
    case kLevelChunk:
      status = P1001DispatchStatus(ConvertP1001LevelChunkToP2225(body, prepared.body));
      break;
    case kSubChunk:
      status = P1001DispatchStatus(
          ConvertP1001SubChunkToP2225(body, std::forward<ProjectBlock>(project_block), prepared.body));
      break;
    default:
      return Status::Rejected;
  }
  if (status == Status::Converted) output = std::move(prepared);
  return status;
}

[[nodiscard]] inline P1001BackendDispatchStatus DispatchP2225ToP1001Reference(
    std::uint32_t packet_id, std::string_view body, P1001PreparedBackendIngress& output,
    std::uint64_t self_runtime_id = 0, P1001StackSlotScope stack_scope = P1001StackSlotScope::PlayerInventory,
    const P1001MainHandItemAccess& item_access = {}, const P1001LoadedContainerLookup& lookup_container = {},
    const P1001LoadedBlockLookup& lookup_block = {}, const P1001CreativeCatalog* creative_catalog = nullptr,
    const P1001WorkbenchCatalog* workbench_catalog = nullptr,
    const std::optional<P1001MiningProgress>& previous_mining = {}) {
  using Status = P1001BackendDispatchStatus;
  using detail::P1001DispatchStatus;
  using namespace p1001_backend;
  P1001PreparedBackendIngress prepared;
  switch (packet_id) {
    case kNetworkStackLatency:
      if (!detail::ValidateP1001NetworkStackLatency(body)) return Status::Malformed;
      prepared.body = body;
      break;
    case kPackResponse:
      if (body.size() > kResourcePackBodyBudget) return Status::TooLarge;
      prepared.pack_response = ConvertP2225VanillaPackResponseToP1001(body, prepared.body);
      if (!prepared.pack_response) return Status::Rejected;
      break;
    case kClientCacheStatus:
      if (body.size() != 1 || static_cast<std::uint8_t>(body.front()) > 1) return Status::Malformed;
      // Neither terrain writer supports cache references.
      prepared.body.assign(1, '\0');
      break;
    case kResourcePacksReadyForValidation:
      if (!body.empty()) return Status::Malformed;
      break;
    case kRespawn: {
      const auto respawn = ReadBootstrapRespawn(body);
      if (!respawn || respawn->player_runtime_id == 0) return Status::Malformed;
      if (respawn->state != static_cast<std::uint8_t>(P1001InitialRespawnState::ClientReadyToSpawn))
        return Status::Unsupported;
      prepared.local_player_runtime_id = respawn->player_runtime_id;
      prepared.body = body;
      break;
    }
    case kServerboundLoadingScreen: {
      const auto loading = ReadBootstrapLoadingScreen(body);
      if (!loading) return Status::Malformed;
      using Event = P1001InitialLoadingEvent;
      const auto event = static_cast<Event>(loading->type);
      // ID-bearing events must be tied to a published ChangeDimension.
      if (loading->id || (event != Event::Start && event != Event::End)) return Status::Unsupported;
      prepared.initial_loading_event = event;
      prepared.body = body;
      break;
    }
    case kSetLocalPlayerAsInitialized: {
      const auto runtime_id = ReadP2225LocalPlayerRuntimeIdForP1001(body);
      if (!runtime_id) return Status::Malformed;
      prepared.local_player_runtime_id = *runtime_id;
      prepared.body = body;
      break;
    }
    case kPlayerAuthInput: {
      const auto status = P1001DispatchStatus(
          ConvertP2225PlayerInputToP1001(
              body, prepared.body, item_access, stack_scope, lookup_block, previous_mining, &prepared.mining_update));
      if (status != Status::Converted) return status;
      break;
    }
    case kCommandRequest: {
      if (self_runtime_id == 0) return Status::Rejected;
      const auto status = P1001DispatchStatus(detail::ValidateP2225CommandRequestForP1001(body));
      if (status != Status::Converted) return status;
      prepared.body = body;
      break;
    }
    case kInventoryTransaction: {
      if (self_runtime_id == 0 || !item_access.binding) return Status::Rejected;
      const auto status = P1001DispatchStatus(ConvertP2225MainHandTransactionToP1001(
          body, prepared.body, item_access, lookup_container, &prepared.world_container_open));
      if (status != Status::Converted) return status;
      break;
    }
    case kMobEquipment: {
      if (self_runtime_id == 0 || !item_access.binding) return Status::Rejected;
      const auto status = P1001DispatchStatus(ConvertP2225MainHandEquipmentToP1001(
          body, prepared.body, self_runtime_id, item_access));
      if (status != Status::Converted) return status;
      break;
    }
    case kInteract: {
      if (self_runtime_id == 0) return Status::Rejected;
      const auto status = P1001DispatchStatus(ConvertP2225OpenInventoryInteractToP1001(
          body, self_runtime_id, prepared.body));
      if (status != Status::Converted) return status;
      break;
    }
    case kContainerClose: {
      const auto status = P1001DispatchStatus(ReadP2225ContainerCloseForP1001(
          body, prepared.container_close.emplace()));
      if (status != Status::Converted) return status;
      prepared.body = body;
      break;
    }
    case kItemStackRequest: {
      if (body.size() > kP1001PersonalStackRequestBodyBudget) return Status::TooLarge;
      if (detail::StartsWithP2225CraftCreative(body)) {
        if (!creative_catalog || stack_scope != P1001StackSlotScope::OpenPersonalInventory) return Status::Rejected;
        prepared.creative_take = true;
        const auto status = P1001DispatchStatus(
            ConvertP2225CreativeTakeToP1001(body, prepared.body, *creative_catalog, item_access));
        if (status != Status::Converted) return status;
      } else if (detail::StartsWithP2225WorkbenchAutoCraft(body)) {
        if (!workbench_catalog || stack_scope != P1001StackSlotScope::OpenWorkbench) return Status::Rejected;
        prepared.workbench_craft = true;
        const auto status = P1001DispatchStatus(
            ConvertP2225WorkbenchCraftToP1001(body, prepared.body, *workbench_catalog, item_access));
        if (status != Status::Converted) return status;
      } else {
        const auto status = P1001DispatchStatus(ConvertP2225PersonalStackRequestToP1001(
            body, prepared.body, stack_scope));
        if (status != Status::Converted) return status;
      }
      break;
    }
    case kRequestChunkRadiusPacket:
      if (!ValidateSharedChunkRadiusRequest(body)) return Status::Malformed;
      prepared.body = body;
      break;
    case kSubChunkRequest:
      if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
      if (!ValidateSubChunkRequestBody(body)) return Status::Malformed;
      prepared.body = body;
      break;
    default:
      return Status::Rejected;
  }
  output = std::move(prepared);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
