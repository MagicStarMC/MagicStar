#include "MagicStar/ProtocolRegistry.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/PacketAdapters/PacketWire.h"

#include "ll/api/Versions.h"
#include "ll/api/event/EventBus.h"
#include "ll/api/event/player/PlayerConnectEvent.h"
#include "ll/api/event/server/ServerStoppingEvent.h"
#include "ll/api/event/world/ServerLevelTickEvent.h"
#include "ll/api/memory/Hook.h"
#include "ll/api/mod/NativeMod.h"
#include "ll/api/mod/RegisterHelper.h"
#include "ll/api/service/Bedrock.h"

#include "mc/network/NetworkConnection.h"
#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/IPacketHandlerDispatcher.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/ServerNetworkHandler.h"
#include "mc/network/connection/DisconnectFailReason.h"
#include "mc/network/packet/RequestNetworkSettingsPacket.h"
#include "mc/network/packet/RequestNetworkSettingsPacketPayload.h"

#ifndef MAGICSTAR_P1001_LOGIN_CANARY_BUILD
#    define MAGICSTAR_P1001_LOGIN_CANARY_BUILD 0
#endif

#ifndef MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    define MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD 0
#endif

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "ll/api/event/player/PlayerAttackEvent.h"
#    include "MagicStar/NativeBlockRegistrySnapshot.h"
#    include "MagicStar/PacketAdapters/P1001LoginFrame.h"
#    include "MagicStar/PacketAdapters/login_frame.h"
#    include "MagicStar/PacketAdapters/p2168_player_chat.h"
#    include "MagicStar/PacketAdapters/p2168_player_requests.h"
#    include "MagicStar/PacketAdapters/p2168_diagnostics.h"
#    include "MagicStar/PacketAdapters/p2168_boss_event.h"
#    include "MagicStar/PacketAdapters/p2168_attribute_layer.h"
#    include "MagicStar/PacketAdapters/p2168_primitive_shapes.h"
#    include "MagicStar/PacketAdapters/p2168_player_skin.h"
#    include "MagicStar/PacketAdapters/p2168_block_actor_data.h"
#    include "MagicStar/PacketAdapters/bootstrap_control.h"
#    include "MagicStar/PacketAdapters/P2225StartGameToP1001.h"
#    include "MagicStar/PacketAdapters/P2225StartGameToP2168.h"
#    include "MagicStar/PacketAdapters/p2168_start_game.h"
#    include "MagicStar/PacketAdapters/p2168_item_registry.h"
#    include "MagicStar/Runtime/P2168InventoryBootstrap.h"
#    include "MagicStar/PacketAdapters/p2168_resource_packs.h"
#    include "MagicStar/PacketAdapters/p2193_resource_packs.h"
#    include "MagicStar/PacketAdapters/p2193_initial_world.h"
#    include "MagicStar/PacketAdapters/p2193_shared_play.h"
#    include "MagicStar/PacketAdapters/p2193_player_controls.h"
#    include "MagicStar/PacketAdapters/p2193_inventory_feedback.h"
#    include "MagicStar/PacketAdapters/p2193_creative_catalog.h"
#    include "MagicStar/PacketAdapters/p2193_data_driven_ui.h"
#    include "MagicStar/PacketAdapters/p2193_telemetry_attributes.h"
#    include "MagicStar/PacketAdapters/p2193_camera.h"
#    include "MagicStar/Runtime/P2193RecipePublication.h"
#    include "MagicStar/PacketAdapters/p2193_pack_controls.h"
#    include "MagicStar/PacketAdapters/p2193_world_content.h"
#    include "MagicStar/Runtime/P2193DimensionTransition.h"
#    include "MagicStar/Runtime/P2193SoundOutbox.h"
#    include "MagicStar/PacketAdapters/p2193_chat_commands.h"
#    include "MagicStar/PacketAdapters/p2193_item_registry.h"
#    include "MagicStar/PacketAdapters/p2193_actor.h"
#    include "MagicStar/PacketAdapters/p2193_inventory.h"
#    include "MagicStar/PacketAdapters/p2193_gameplay.h"
#    include "MagicStar/PacketAdapters/p2193_actor_catalog.h"
#    include "MagicStar/PacketAdapters/p2168_inventory.h"
#    include "MagicStar/PacketAdapters/p2168_transaction_reply.h"
#    include "MagicStar/PacketAdapters/p2168_creative_content.h"
#    include "MagicStar/PacketAdapters/p2168_crafting_data.h"
#    include "MagicStar/PacketAdapters/p2168_available_commands.h"
#    include "MagicStar/PacketAdapters/p2168_native_bootstrap.h"
#    include "MagicStar/PacketAdapters/p2168_optional_bootstrap.h"
#    include "MagicStar/PacketAdapters/p2168_level_event.h"
#    include "MagicStar/PacketAdapters/p2168_legacy_telemetry.h"
#    include "mc/network/RemoteConnector.h"
#    include "MagicStar/PacketAdapters/p2168_map.h"
#    include "MagicStar/PacketAdapters/p2168_position_tracking.h"
#    include "MagicStar/PacketAdapters/p2168_update_equip.h"
#    include "MagicStar/PacketAdapters/p2168_update_trade.h"
#    include "MagicStar/PacketAdapters/p2168_actor.h"
#    include "MagicStar/PacketAdapters/p2168_player_auth_input.h"
#    include "MagicStar/PacketAdapters/p2168_sound.h"
#    include "MagicStar/PacketAdapters/P2225InitialWorldToP2168.h"
#    include <fstream>
#    include "MagicStar/PacketAdapters/P2225ResourcePacks.h"
#    include "MagicStar/PacketAdapters/P2225PlayerAuthInput.h"
#    include "MagicStar/PacketAdapters/P2225PlayerMovement.h"
#    include "MagicStar/PacketAdapters/p2225_movement_requests.h"
#    include "MagicStar/PacketAdapters/P2225ChunkDelivery.h"
#    include "MagicStar/PacketAdapters/P2225BlockUpdates.h"
#    include "MagicStar/PacketAdapters/P2225Inventory.h"
#    include "MagicStar/PacketAdapters/P2225Animate.h"
#    include "MagicStar/PacketAdapters/P1001AnvilDamage.h"
#    include "MagicStar/PacketAdapters/P2225Sound.h"
#    include "MagicStar/PacketAdapters/P1001ItemStackRequest.h"
#    include "MagicStar/PacketAdapters/P1001InventoryTransaction.h"
#    include "MagicStar/PacketAdapters/P2225PlayerList.h"
#    include "MagicStar/PacketAdapters/P2225CameraPresets.h"
#    include "MagicStar/PacketAdapters/P2225CreativeContent.h"
#    include "MagicStar/PacketAdapters/P2225CraftingData.h"
#    include "MagicStar/PacketAdapters/P2225ActorData.h"
#    include "MagicStar/PacketAdapters/P2225AddActor.h"
#    include "MagicStar/PacketAdapters/P2225AddItemActor.h"
#    include "MagicStar/PacketAdapters/P1001BodyPacket.h"
#    include "MagicStar/MovementPositionProbe.h"
#    include "mc/world/level/Level.h"
#    include "mc/world/level/storage/LevelData.h"
#    include "mc/world/actor/player/Player.h"
#    include "mc/world/level/BlockSource.h"
#    include <thread>
#    include "mc/network/packet/PlayerListPacket.h"
#    include "mc/network/packet/CameraPresetsPacket.h"
#    include "mc/deps/shared_types/v1_26_50/camera/CameraPreset.h"
#    include "mc/network/LoopbackPacketSender.h"
#    include "mc/network/ClientNetworkSystem.h"
#    include "mc/network/ServerNetworkSystem.h"
#    include <functional>
#    include <variant>
#    include "mc/network/NetworkIdentifierWithSubId.h"
#    include "mc/world/actor/player/PlayerListEntry.h"
#    include "mc/network/packet/InventoryContentPacket.h"
#    include "mc/network/packet/InventorySlotPacket.h"
#    include "mc/network/packet/ActorEventPacket.h"
#    include "mc/network/packet/PlayerActionPacket.h"
#    include "mc/network/packet/SetLastHurtByPacket.h"
#    include "mc/network/packet/CommandOutputPacket.h"
#    include "mc/network/packet/SetDefaultGameTypePacket.h"
#    include "mc/network/packet/CompletedUsingItemPacket.h"
#    include "mc/network/packet/ClientboundControlSchemeSetPacket.h"
#    include "mc/network/packet/ClientboundDataDrivenUIShowScreenPacket.h"
#    include "mc/network/packet/ClientboundDataStorePacket.h"
#    include "mc/network/packet/ClientboundTextureShiftPacket.h"
#    include "mc/network/packet/LocatorBarPacket.h"
#    include "mc/network/packet/PlayerLocationPacket.h"
#    include "mc/network/packet/StructureTemplateDataResponsePacket.h"
#    include "mc/network/packet/NpcDialoguePacket.h"
#    include "mc/network/packet/ShowStoreOfferPacket.h"
#    include "mc/network/packet/AgentAnimationPacket.h"
#    include "mc/network/packet/MovementEffectPacket.h"
#    include "mc/network/packet/ContainerRegistryCleanupPacket.h"
#    include "mc/network/packet/ContainerClosePacket.h"
#    include "mc/network/packet/ContainerOpenPacket.h"
#    include "mc/network/packet/InventoryTransactionPacket.h"
#    include "mc/world/inventory/transaction/InventoryAction.h"
#    include "mc/world/inventory/transaction/InventoryTransactionItemGroup.h"
#    include "mc/network/packet/ItemStackResponseContainerInfo.h"
#    include "mc/network/packet/ItemStackResponseInfo.h"
#    include "mc/network/packet/ItemStackResponsePacket.h"
#    include "mc/world/item/ItemStack.h"
#    include "mc/world/item/Item.h"
#    include "mc/common/SharedPtr.h"
#    include "mc/world/item/registry/ItemRegistryRef.h"
#    include "mc/deps/core/string/HashedString.h"
#    include "mc/network/packet/ClientCacheStatusPacket.h"
#    include "mc/network/packet/LevelChunkPacket.h"
#    include "mc/network/packet/SubChunkPacket.h"
#    include "mc/network/packet/SubChunkRequestPacket.h"
#    include "mc/network/packet/UpdateBlockPacket.h"
#    include "mc/network/packet/UpdateBlockSyncedPacket.h"
#    include "mc/network/packet/UpdateSubChunkBlocksPacket.h"
#    include "mc/network/packet/UpdateSubChunkNetworkBlockInfo.h"
#    include "mc/network/packet/ResourcePackClientResponsePacket.h"
#    include "mc/network/packet/PlayerAuthInputPacket.h"
#    include "mc/network/packet/MovePlayerPacket.h"
#    include "mc/deps/core/utility/ReadOnlyBinaryStream.h"
#    include "mc/network/packet/StartGamePacket.h"
#    include "mc/network/packet/ServerboundLoadingScreenPacketType.h"
#    include "mc/world/level/block/definition/ServerBlockProperty.h"
#    include "mc/network/packet/LoginPacket.h"
#    include "mc/network/packet/LoginPacketPayload.h"
#    include "mc/network/packet/DisconnectPacket.h"
#    include "mc/network/packet/PlayStatusPacket.h"
#    include "mc/network/MinecraftPacketIds.h"
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/ConnectionProtocolRoutes.h"
#    include "MagicStar/MovementPositionProbe.h"
#    include "MagicStar/PacketAdapters/BlockStateNetworkHash.h"
#    include "MagicStar/PacketAdapters/P1001ChunkDelivery.h"
#    include "MagicStar/PacketAdapters/P1001InboundAdapter.h"
#    include "MagicStar/PacketAdapters/P1001LoginFrame.h"
#    include "MagicStar/PacketAdapters/P1001InventoryAdapter.h"
#    include "MagicStar/PacketAdapters/P1001InventorySlotView.h"
#    include "MagicStar/PacketAdapters/P1001SoundAdapter.h"
#    include "MagicStar/PacketAdapters/P1001TransactionAdapter.h"
#    include "MagicStar/PacketAdapters/P1001GraphicsAdapter.h"
#    include "MagicStar/PacketAdapters/P1001AttributeLayerAdapter.h"
#    include "MagicStar/PacketAdapters/P1001StartGameAdapter.h"
#    include "MagicStar/PacketAdapters/P1001BodyPacket.h"
#    include "mc/deps/identity/edu_common/MessToken.h"
#    include "mc/network/packet/LoginPacket.h"
#    include "mc/network/packet/LoginPacketPayload.h"
#    include "mc/network/packet/ClientToServerHandshakePacket.h"
#    include "mc/network/MinecraftPackets.h"
#    include "mc/network/packet/SubChunkRequestPacket.h"
#    include "mc/network/packet/SubChunkPacket.h"
#    include "mc/network/packet/LevelChunkPacket.h"
#    include "mc/network/packet/ClientCacheStatusPacket.h"
#    include "mc/network/packet/ClientCacheBlobStatusPacket.h"
#    include "mc/network/packet/LevelSoundEventPacket.h"
#    include "mc/network/packet/InventoryTransactionPacket.h"
#    include "mc/network/packet/PlayerAuthInputPacket.h"
#    include "mc/network/packet/ClientMovementPredictionSyncPacket.h"
#    include "mc/network/packet/StartGamePacket.h"
#    include "mc/network/packet/BiomeDefinitionListPacket.h"
#    include "mc/network/packet/BossEventPacket.h"
#    include "mc/network/packet/GraphicsOverrideParameterPacket.h"
#    include "mc/network/packet/ClientboundAttributeLayerSyncPacket.h"
#    include "mc/network/packet/InventoryContentPacket.h"
#    include "mc/network/packet/InventorySlotPacket.h"
#    include "mc/world/item/ItemStack.h"
#    include "mc/world/level/block/Block.h"
#    include "mc/world/level/block/registry/BlockTypeRegistry.h"
#    include "mc/world/level/chunk/SubChunk.h"
#    include "mc/platform/threading/SpinLockImpl.h"
#    include "mc/world/level/Level.h"
#    include "mc/world/actor/player/Player.h"
#    include "mc/world/level/BlockPalette.h"
#    include "mc/deps/nbt/CompoundTagVariant.h"
#    include "mc/world/level/biome/serialization/BiomeDefinitionData.h"
#    include "mc/entity/components/PackedItemUseLegacyInventoryTransaction.h"
#    include "mc/deps/core/utility/ReadOnlyBinaryStream.h"
#    include "mc/world/inventory/transaction/ComplexInventoryTransaction.h"
#    include "mc/world/inventory/transaction/InventoryAction.h"
#    include "mc/world/inventory/transaction/ItemUseInventoryTransaction.h"
#    include "mc/world/inventory/transaction/ItemUseOnActorInventoryTransaction.h"
#    include "mc/world/inventory/transaction/ItemReleaseInventoryTransaction.h"
#    include "mc/world/level/block/LevelSoundEventMap.h"
#    include "mc/network/NetworkIdentifierWithSubId.h"
#    include "mc/network/MinecraftPacketIds.h"
#    include "mc/network/Packet.h"
#endif

#include <cstddef>
#include <cstdint>
#include <cmath>
#include <array>
#include <algorithm>
#include <atomic>
#include <memory>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <span>
#include <unordered_map>
#include <vector>

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
#    include <bit>
#    include <type_traits>
#    if !defined(_WIN32)
#        include <cstdlib>
#    endif
#endif

#if defined(_WIN32)
#    include <Windows.h>
#    include <bcrypt.h>
#    pragma comment(lib, "bcrypt.lib")
#endif

namespace magicstar {
namespace {

constexpr int kCanonicalProtocol = ProtocolRegistry::kCanonicalProtocol;
constexpr int kNativeRejectProtocol = 0;
constexpr char kTargetBdsSha256[] =
    "D7B26D6C5E8F3E910F66E8CBF7E1DFDE06E570032349BF7ABDD070DEB6E9D884";

static_assert(sizeof(RequestNetworkSettingsPacketPayload) == 4,
              "MagicStar requires the LL 26.60 RequestNetworkSettings payload layout");
static_assert(offsetof(RequestNetworkSettingsPacketPayload, mClientNetworkVersion) == 0,
              "MagicStar requires the protocol field at payload offset zero");
static_assert(sizeof(NetworkIdentifier) == 176,
              "MagicStar requires the LL 26.60 NetworkIdentifier layout");
static_assert(sizeof(IPacketHandlerDispatcher) == sizeof(void*),
              "MagicStar requires the Windows x64 dispatcher interface layout");

// The public interface declares the virtual destructor before handle. Our
// Windows x64 compiler emits vcall{8}; LL's slot helper misses this short thunk.
constexpr std::size_t kRequestDispatcherHandleSlot = 1;

std::uintptr_t gRequestDispatcherTarget = 0;

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
std::optional<packet_adapters::P1001StackRequestItemIdentity> resolveLatestStackRequestItem(
    std::int16_t itemId, std::uint32_t aux
) {
    auto level = ll::service::getLevel();
    if (!level || aux > 32767) { return std::nullopt; }
    auto definition = level->getItemRegistry().getItem(itemId).lock();
    if (!definition.get()) { return std::nullopt; }
    ItemStack item;
    item.reinit(*definition.get(), 1, static_cast<int>(aux));
    if (item.isNull() || item.getId() != itemId) { return std::nullopt; }
    return packet_adapters::P1001StackRequestItemIdentity{
        item.getTypeName(), item.mBlock ? static_cast<std::uint32_t>(item.mBlock->mNetworkId) : 0
    };
}

std::optional<packet_adapters::ItemIdentity> ResolveLatestNamedItem(
    std::string_view name, std::uint32_t metadata) {
  auto level = ll::service::getLevel();
  if (!level || metadata > 32767) return std::nullopt;
  auto definition = level->getItemRegistry().getItem(HashedString(name)).lock();
  if (!definition.get()) return std::nullopt;
  ItemStack item;
  item.reinit(*definition.get(), 1, static_cast<int>(metadata));
  if (item.isNull() || item.getTypeName() != name) return std::nullopt;
  return packet_adapters::ItemIdentity{
      item.getTypeName(),
      item.mBlock ? static_cast<std::uint32_t>(item.mBlock->mNetworkId) : 0};
}
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
constexpr int kP1001Protocol = 1001;
static_assert(sizeof(LoginPacketPayload) == 16,
              "MagicStar requires the LL 26.20 Login payload layout");
static_assert(offsetof(LoginPacketPayload, mClientNetworkVersion) == 0,
              "MagicStar requires the Login protocol field at payload offset zero");
static_assert(std::is_base_of_v<LoginPacketPayload, LoginPacket>,
              "MagicStar requires LoginPacket to expose the generated Login payload base");
static_assert(std::is_base_of_v<Packet, ClientToServerHandshakePacket>,
              "MagicStar requires ClientToServerHandshakePacket to derive from Packet");
static_assert(offsetof(NetworkConnection, mId) == 0 && sizeof(decltype(NetworkConnection::mId)) == 176,
              "MagicStar requires the LL 26.20 connection identity layout");
static_assert(static_cast<int>(MinecraftPacketIds::SubChunkRequestPacket) == 175
              && static_cast<int>(MinecraftPacketIds::ResourcePackChunkRequest) == 84
              && static_cast<int>(MinecraftPacketIds::ClientCacheBlobStatusPacket) == 135,
              "MagicStar requires the pinned chunk request wire IDs");
static_assert(static_cast<int>(MinecraftPacketIds::InventoryContent) == 49
              && static_cast<int>(MinecraftPacketIds::InventorySlot) == 50
              && static_cast<int>(MinecraftPacketIds::MobArmorEquipment) == 32,
              "MagicStar requires the pinned inventory wire IDs");
static_assert(static_cast<int>(MinecraftPacketIds::ServerboundDiagnosticsPacket) == 315,
              "MagicStar requires the pinned diagnostics wire ID");
static_assert(static_cast<int>(MinecraftPacketIds::ClientCacheStatus) == 129
              && static_cast<int>(MinecraftPacketIds::ClientCacheMissResponsePacket) == 136
              && static_cast<int>(MinecraftPacketIds::FullChunkData) == 58
              && static_cast<int>(MinecraftPacketIds::SubChunkPacket) == 174,
              "MagicStar requires the pinned chunk delivery wire IDs");

enum class StageDiagnosticStage : std::size_t {
    NativeAuthSuccessCallbackEntry,
    NativeLoginValidationEntry,
    ServerToClientHandshakeSendCallUncorrelated,
    ClientToServerHandshakeHandleUncorrelated,
    PlayerConnectEventUncorrelated,
    Count,
};

enum class StageDiagnosticFault {
    Unset,
    AuthHookInstallFailure,
    ValidationHookInstallFailure,
    PlayerConnectListenerUnavailable,
    Invalid,
};

enum class P1001OutboundDisposition {
    PassOriginal,
    Convert,
    Reject,
};
#endif

enum class RequestDisposition {
    PassOriginal,
    NativeVersionReject,
    Drop,
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD || MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    ForwardCanonicalCanary,
#endif
};

enum class NativeHookLifecycle {
    Inactive,
    Active,
    RemovalPending,
};

using native::SessionIdentity;
using native::sessionIdentity;
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD || MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
using native::snapshotOutboundIdentifier;
#endif

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
enum class LatestLoginState { None, AwaitingLogin, Prepared, Forwarded, Closing };
enum class P2193WorldSendDisposition { Reject, Skip, Forward };
struct P2193PreparedWorldPacket {
  P2193WorldSendDisposition disposition = P2193WorldSendDisposition::Reject;
  std::unique_ptr<packet_adapters::P1001BodyPacket> packet;
  P2193RecipePublication::CatalogPtr published_on_send;
};
enum class LatestStartGameDisposition {
  PassOriginal,
  Negotiating,
  Joining,
  Convert,
  Reject
};

bool OwnsLatestIngress(int protocol, LatestLoginState state) {
  return protocol == 2168 ||
         ((protocol == 1001 || protocol == 2193) && state != LatestLoginState::None);
}

bool DiscardP2193ForwardedRequest(std::uint32_t id) {
  switch (id) {
    case 18:  // MoveActorAbsolute, superseded by authenticated input
    case 19:  // MovePlayer
    case 32:  // MobArmorEquipment, server state
    case 39:  // SetActorData
    case 40:  // SetActorMotion
    case 41:  // SetActorLink
    case 326: // PlayerLocation
    case 37:  // Deprecated ActorFall
    case 53:  // Deprecated CraftingEvent
    case 55:  // Deprecated AdventureSettings
    case 173: // Deprecated PhotoInfoRequest
    case 94:  // Split-screen uses a separate connection identity.
    case 135: // The adapted route negotiates no blob cache.
    case 156: // PacketViolationWarning, no dedicated server handler
    case 305: // RefreshEntitlements
    case 354: // Source-only stonecutter selection
    case 356: // Source-only matchmaking cancellation
    case 357: // Block passenger state is server-originating.
    case 358: // Source-only cursor drag
    case 360: // Source-only signed audio registration
      return true;
    default:
      return false;
  }
}

bool IsP2193NativeWorldEnvironmentPacket(MinecraftPacketIds id) {
  // Both versions serialize these fields without translated registry IDs.
  switch (id) {
    case MinecraftPacketIds::SetTime:
    case MinecraftPacketIds::SetSpawnPosition:
    case MinecraftPacketIds::SetCommandsEnabled:
    case MinecraftPacketIds::SetDifficulty:
    case MinecraftPacketIds::GameRulesChanged:
    case MinecraftPacketIds::PlayerFogSetting:
    case MinecraftPacketIds::UpdateAdventureSettingsPacket:
      return true;
    default:
      return false;
  }
}

bool IsP2193ActorPacket(MinecraftPacketIds id) {
  switch (id) {
    case MinecraftPacketIds::AddActor:
    case MinecraftPacketIds::RemoveActor:
    case MinecraftPacketIds::MoveAbsoluteActor:
    case MinecraftPacketIds::UpdateAttributes:
    case MinecraftPacketIds::SetActorData:
    case MinecraftPacketIds::SetActorMotion:
    case MinecraftPacketIds::SetActorLink:
    case MinecraftPacketIds::SetHealth:
    case MinecraftPacketIds::Animate:
    case MinecraftPacketIds::MoveDeltaActor:
    case MinecraftPacketIds::UpdateAbilitiesPacket:
      return true;
    default:
      return false;
  }
}

bool IsP2193NativeMovementPacket(MinecraftPacketIds id) {
  switch (id) {
    case MinecraftPacketIds::ServerPlayerPostMovePosition:
    case MinecraftPacketIds::MovePlayer:
    case MinecraftPacketIds::MotionPredictionHints:
    case MinecraftPacketIds::CorrectPlayerMovePredictionPacket:
    case MinecraftPacketIds::PlayerClientInputPermissions:
    case MinecraftPacketIds::MovementEffect:
    case MinecraftPacketIds::ClientboundControlSchemeSetPacket:
      return true;
    default:
      return false;
  }
}

bool IsP2193ItemBindingPacket(MinecraftPacketIds id) {
  switch (id) {
    case MinecraftPacketIds::AddPlayer:
    case MinecraftPacketIds::AddItemActor:
    case MinecraftPacketIds::TakeItemActor:
    case MinecraftPacketIds::ActorEvent:
    case MinecraftPacketIds::PlayerEquipment:
    case MinecraftPacketIds::MobArmorEquipment:
    case MinecraftPacketIds::PlayerHotbar:
    case MinecraftPacketIds::InventoryContent:
    case MinecraftPacketIds::CreativeContent:
    case MinecraftPacketIds::CraftingData:
    case MinecraftPacketIds::UnlockedRecipes:
    case MinecraftPacketIds::UpdateTrade:
    case MinecraftPacketIds::UpdateEquip:
    case MinecraftPacketIds::TrimData:
    case MinecraftPacketIds::InventorySlot:
    case MinecraftPacketIds::CompletedUsingItem:
      return true;
    default:
      return false;
  }
}

bool IsP2193BlockUpdatePacket(MinecraftPacketIds id) {
  return id == MinecraftPacketIds::UpdateBlock || id == MinecraftPacketIds::UpdateBlockSynced ||
         id == MinecraftPacketIds::UpdateSubChunkBlocks;
}

using P2168InventoryState =
    P2168InventoryBootstrap<packet_adapters::P1001BodyPacket, packet_adapters::P2168ItemBinding>;
using P2168InventoryBatch = P2168InventoryState::Batch;
using P2193SoundDelivery = P2193SoundOutbox<packet_adapters::P1001BodyPacket>;

packet_adapters::P2168InventoryStatus ConvertP2168BoundInventory(
    MinecraftPacketIds id, std::string_view body, std::string& target,
    const packet_adapters::P2168ItemBinding& binding) {
  switch (id) {
    case MinecraftPacketIds::InventoryContent:
      return packet_adapters::P2225InventoryContentToP2168(body, target, binding);
    case MinecraftPacketIds::InventorySlot:
      return packet_adapters::P2225InventorySlotToP2168(body, target, binding);
    case MinecraftPacketIds::InventoryTransaction:
      return packet_adapters::P2225InventoryTransactionToP2168(body, target, binding);
    default:
      return packet_adapters::P2168InventoryStatus::Unsupported;
  }
}

static_assert(static_cast<int>(MinecraftPacketIds::ItemRegistryPacket) == 162,
              "MagicStar requires the pinned item registry wire ID");

std::optional<std::string> Sha256Lowercase(std::string_view body) {
#if defined(_WIN32)
  if (body.size() > std::numeric_limits<ULONG>::max()) {
    return std::nullopt;
  }
  struct HashState {
    std::vector<unsigned char> object;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    ~HashState() {
      if (hash) {
        BCryptDestroyHash(hash);
      }
      if (algorithm) {
        BCryptCloseAlgorithmProvider(algorithm, 0);
      }
    }
  } state;
  if (BCryptOpenAlgorithmProvider(&state.algorithm, BCRYPT_SHA256_ALGORITHM,
                                  nullptr, 0) != 0) {
    return std::nullopt;
  }
  ULONG object_length = 0;
  ULONG result_length = 0;
  if (BCryptGetProperty(state.algorithm, BCRYPT_OBJECT_LENGTH,
                        reinterpret_cast<PUCHAR>(&object_length),
                        sizeof(object_length), &result_length, 0) != 0 ||
      object_length == 0) {
    return std::nullopt;
  }
  state.object.resize(object_length);
  if (BCryptCreateHash(state.algorithm, &state.hash, state.object.data(),
                       object_length, nullptr, 0, 0) != 0 ||
      BCryptHashData(state.hash,
                     reinterpret_cast<PUCHAR>(const_cast<char*>(body.data())),
                     static_cast<ULONG>(body.size()), 0) != 0) {
    return std::nullopt;
  }
  std::array<unsigned char, 32> digest{};
  if (BCryptFinishHash(state.hash, digest.data(),
                       static_cast<ULONG>(digest.size()), 0) != 0) {
    return std::nullopt;
  }
  constexpr char kHexDigits[] = "0123456789abcdef";
  std::string hex(digest.size() * 2, '0');
  for (std::size_t index = 0; index < digest.size(); ++index) {
    hex[index * 2] = kHexDigits[digest[index] >> 4];
    hex[index * 2 + 1] = kHexDigits[digest[index] & 0x0f];
  }
  return hex;
#else
  return std::nullopt;
#endif
}

struct LatestConnectionSelection {
    LatestStartGameDisposition disposition = LatestStartGameDisposition::PassOriginal;
    int protocol = 0;
    std::uint64_t sequence = 0;
    std::shared_ptr<BatchedNetworkPeer> peer;
    SessionIdentity connection_identity;
    std::shared_ptr<const packet_adapters::P2168ItemBinding> item_binding;
    std::shared_ptr<const packet_adapters::P2168RecipeCatalog> recipe_catalog;
};

struct AuthenticatedPlayerIdentity {
  std::string uuid;
  std::uint64_t runtime_id;
  bool operator==(AuthenticatedPlayerIdentity const&) const = default;
};

struct P2168IngressSelection {
  LatestConnectionSelection connection;
  std::optional<std::uint64_t> player_runtime_id;
  std::optional<std::int64_t> player_unique_id;
  std::optional<AuthenticatedPlayerIdentity> authenticated_player;
  std::thread::id simulation_thread;
};

enum class P2168DisconnectRoute { Transport, Player };

struct P2168DisconnectRequest {
    LatestConnectionSelection selection;
    std::shared_ptr<const NetworkIdentifier> source;
    P2168DisconnectRoute route;
};

bool IsolatedLatestLoginRequested(char const* variable) {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    auto length = GetEnvironmentVariableA(variable, value.data(), static_cast<DWORD>(value.size()));
    if (length != 8 || std::string_view(value.data(), length) != "isolated") { return false; }
    std::array<wchar_t, 32768> path{};
    auto pathLength = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (pathLength == 0 || pathLength >= path.size()) { return false; }
    std::wstring_view executable(path.data(), pathLength);
    constexpr std::wstring_view prefix = L"";
    constexpr std::wstring_view suffix = L"\\bedrock_server_mod.exe";
    if (executable.size() != prefix.size() + 12 + suffix.size()
        || !executable.starts_with(prefix) || !executable.ends_with(suffix)) { return false; }
    for (auto digit : executable.substr(prefix.size(), 12)) {
        if (!((digit >= L'0' && digit <= L'9') || (digit >= L'a' && digit <= L'f'))) { return false; }
    }
    return true;
#    else
    return false;
#    endif
}
bool latestStartGameEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    auto length = GetEnvironmentVariableA("MAGICSTAR_LATEST_P1001_START_GAME", value.data(), static_cast<DWORD>(value.size()));
    return length == 8 && std::string_view(value.data(), length) == "isolated" &&
           IsolatedLatestLoginRequested("MAGICSTAR_LATEST_P1001_LOGIN");
#    else
    return false;
#    endif
}
bool P2168BootstrapEnvironmentEnabled() {
#if defined(_WIN32)
  std::array<char, 9> value{};
  auto length =
      GetEnvironmentVariableA("MAGICSTAR_LATEST_P2168_BOOTSTRAP", value.data(),
                              static_cast<DWORD>(value.size()));
  return length == 8 && std::string_view(value.data(), length) == "isolated" &&
         latestStartGameEnvironmentEnabled();
#else
  return false;
#endif
}
bool latestMovementProbeEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    auto length = GetEnvironmentVariableA(
        "MAGICSTAR_LATEST_P1001_MOVEMENT_PROBE", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    return false;
#    endif
}
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD

// Temporary samples describe one recipient connection; none of these scalar values are logged.
struct RespawnBindingSample {
    std::uint64_t runtimeId = 0;
    std::array<float, 3> position{};
};

bool bindingPositionFinite(std::array<float, 3> const& position) {
    for (auto value : position) {
        if (!std::isfinite(value) || std::abs(value) > 30000000.0F) { return false; }
    }
    return true;
}

bool bindingPositionRequestable(std::array<float, 3> const& position) {
    if (!bindingPositionFinite(position)) { return false; }
    auto y = std::floor(static_cast<double>(position[1]) / 16.0);
    return y >= -127.0 && y <= 126.0;
}

unsigned bindingPositionRelation(std::array<float, 3> const& a, std::array<float, 3> const& b) {
    if (!bindingPositionFinite(a) || !bindingPositionFinite(b)) { return 0; }
    if (a == b) { return 1; }
    auto horizontal = std::abs(a[0] - b[0]) <= 0.001F && std::abs(a[2] - b[2]) <= 0.001F;
    if (horizontal && std::abs(a[1] - b[1]) <= 0.001F) { return 2; }
    return horizontal ? 3 : 4;
}

std::optional<RespawnBindingSample> readRespawnBindingSample(MinecraftPacketIds id, std::string_view body) {
    if ((id != MinecraftPacketIds::StartGame && id != MinecraftPacketIds::Respawn)
        || body.size() > (id == MinecraftPacketIds::StartGame ? packet_adapters::kStartGameBodyBudget : 23U)) {
        return std::nullopt;
    }
    std::size_t offset = 0;
    RespawnBindingSample sample;
    if (id == MinecraftPacketIds::StartGame) {
        if (!packet_adapters::wire::readVarUInt<std::uint64_t>(body, offset)) { return std::nullopt; }
        auto runtime = packet_adapters::wire::readVarUInt<std::uint64_t>(body, offset);
        if (!runtime || !packet_adapters::wire::readVarUInt<std::uint32_t>(body, offset)) { return std::nullopt; }
        sample.runtimeId = *runtime;
    }
    if (body.size() - offset < 12) { return std::nullopt; }
    for (auto& value : sample.position) {
        value = std::bit_cast<float>(packet_adapters::wire::little32(body.substr(offset, 4)));
        offset += 4;
    }
    if (id == MinecraftPacketIds::Respawn) {
        if (offset >= body.size() || static_cast<std::uint8_t>(body[offset++]) != 1) { return std::nullopt; }
        auto runtime = packet_adapters::wire::readVarUInt<std::uint64_t>(body, offset);
        if (!runtime || offset != body.size()) { return std::nullopt; }
        sample.runtimeId = *runtime;
    }
    return sample;
}

std::optional<packet_adapters::SoundEventIdentity> soundIdentityFromId(std::uint32_t id) {
    auto const& mapping = LevelSoundEventMap::map();
    auto entry = mapping.mLeft.find(static_cast<SharedTypes::Legacy::LevelSoundEvent>(id));
    if (entry == mapping.mLeft.end()) {
        return std::nullopt;
    }
    auto reverse = mapping.mRight.find(entry->second);
    if (reverse == mapping.mRight.end() || reverse->second != entry->first) {
        return std::nullopt;
    }
    return packet_adapters::SoundEventIdentity{id, entry->second};
}

std::optional<packet_adapters::SoundEventIdentity> soundIdentityFromName(std::string_view name) {
    auto const& mapping = LevelSoundEventMap::map();
    auto entry = mapping.mRight.find(std::string(name));
    if (entry == mapping.mRight.end()) {
        return std::nullopt;
    }
    auto reverse = mapping.mLeft.find(entry->second);
    if (reverse == mapping.mLeft.end() || reverse->second != entry->first) {
        return std::nullopt;
    }
    return packet_adapters::SoundEventIdentity{static_cast<std::uint32_t>(entry->second), reverse->second};
}
#endif

} // namespace

class MagicStar {
public:
    using SessionKey = std::string;

    static MagicStar& getInstance() {
        static MagicStar instance;
        return instance;
    }

    MagicStar() : mSelf(*ll::mod::NativeMod::current()) {}

    [[nodiscard]] ll::mod::NativeMod& getSelf() const { return mSelf; }

    bool load() {
        getSelf().getLogger().info("MagicStar F001 loading");
        return true;
    }

    bool enable();
    bool disable();
    bool unload();

    // Called by the RequestNetworkSettings hook. Rejection is delegated to the
    // native version-mismatch path because disconnectClient is unsafe this early.
    RequestDisposition processRequest(NetworkIdentifier const& source,
                                      RequestNetworkSettingsPacket const& packet
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
                                      ,
                                      LatestConnectionSelection& captured
#endif
    );

    void bindIngress(NetworkIdentifier const& source, std::shared_ptr<BatchedNetworkPeer> const& peer, int protocol) noexcept;
    void observeIngress(BatchedNetworkPeer const* peer, std::string_view frame
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
                        , LatestConnectionSelection const& captured
#endif
    ) noexcept;

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    NetworkPeer::DataStatus prepareLatestIngressFrame(
        BatchedNetworkPeer const* peer, std::string& frame,
        LatestConnectionSelection const& captured) noexcept;
    bool processLatestLogin(NetworkIdentifier const& source,
                            std::shared_ptr<LoginPacket> const& packet,
                            LatestConnectionSelection& captured) noexcept;
    bool IsLatestLoginProtocolReady(int protocol) const;
    bool IsLatestWorldProtocolReady(int protocol) const;
    bool IsLatestLoginCurrent(LatestConnectionSelection const&,
                              LatestLoginState);
    bool AcceptP2193ServerSend(LatestConnectionSelection const&, packet_adapters::P2193ServerSend, std::string_view);
    bool CanOmitP2193Registration(LatestConnectionSelection const&);
    std::optional<std::uint64_t> P2193PlayNotificationRuntime(
        LatestConnectionSelection const&, MinecraftPacketIds);
    P2193SoundDelivery::Decision QueueP2193Sound(
        LatestConnectionSelection const&, Packet const&, packet_adapters::P2193SoundPacket);
    P2193SoundDelivery::PacketPtr NextP2193Sound(LatestConnectionSelection const&);
    bool PublishP2193DimensionChange(LatestConnectionSelection const&, const P2193DimensionChange&);
    void CompleteP2193RecipeSend(LatestConnectionSelection const&, P2193RecipePublication::CatalogPtr);
    enum class P2193CommandCatalog { Pending, Published };
    bool SetP2193CommandCatalog(LatestConnectionSelection const&, P2193CommandCatalog);
    P2193PreparedWorldPacket PrepareP2193WorldPacket(
        LatestConnectionSelection const&, Packet const&);
    void FinishP2193Close(LatestConnectionSelection const&) noexcept;
    LatestConnectionSelection CaptureLatestIngressSelection(
        BatchedNetworkPeer const*);
    void RejectLatestIngressSelection(
        LatestConnectionSelection const&) noexcept;
    LatestConnectionSelection SelectLatestConnection(NetworkIdentifier const&);
    bool IsLatestConnectionCurrent(NetworkIdentifier const&, LatestConnectionSelection const&);
    bool IsP2168BootstrapAnnouncementCurrent(
        NetworkIdentifier const&, LatestConnectionSelection const&);
    bool BindLatestPlayerIdentity(
        LatestConnectionSelection const&, AuthenticatedPlayerIdentity const&);
    bool IsP2168StartGamePlayerCurrent(
        NetworkIdentifier const&, LatestConnectionSelection const&,
        std::uint64_t runtime_id, std::int64_t unique_id);
    bool BeginP2168ItemRegistrySend(NetworkIdentifier const&, LatestConnectionSelection const&);
    P2168InventoryDelivery RouteP2168EarlyInventory(
        NetworkIdentifier const&, LatestConnectionSelection const&, packet_adapters::P2168InventoryStatus,
        std::unique_ptr<packet_adapters::P1001BodyPacket>&, std::shared_ptr<const packet_adapters::P2168ItemBinding>&);
    bool BeginP2168RecipeSend(NetworkIdentifier const&, LatestConnectionSelection const&);
    void FinishP2168RecipeSend(
        NetworkIdentifier const&, LatestConnectionSelection const&,
        std::shared_ptr<const packet_adapters::P2168RecipeCatalog>);
    bool CommitP2168ItemRegistrySend(
        NetworkIdentifier const&, LatestConnectionSelection const&,
        std::shared_ptr<const packet_adapters::P2168ItemBinding> const& binding, P2168InventoryBatch&
    );
    void observeLatestJoinSend(NetworkIdentifier const&, LatestConnectionSelection const&, MinecraftPacketIds) noexcept;
    void ObserveP2168Telemetry(LatestConnectionSelection const&, packet_adapters::P2168TelemetryStatus) noexcept;
    void ObserveP2168FilteredLevelEvent(
        LatestConnectionSelection const&, packet_adapters::P2168LevelEventStatus, std::string_view) noexcept;
    void MarkP2168SpawnForwarded(LatestConnectionSelection const&) noexcept;
    bool SkipP2168UnadaptedEgress(LatestConnectionSelection const&, MinecraftPacketIds);
    void observeLatestBlockDefinitions(NetworkIdentifier const&, LatestConnectionSelection const&, StartGamePacket const&) noexcept;
    void rejectLatestStartGame(NetworkIdentifier const&, SubClientId, LatestConnectionSelection const&) noexcept;
    void markLatestStartGameForwarded(
        NetworkIdentifier const& source, LatestConnectionSelection const& expected,
        std::uint64_t runtimeId, SubClientId recipientSubId,
        std::optional<std::int64_t> uniqueId = std::nullopt
    ) noexcept;
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    bool processLogin(NetworkIdentifier const& source, std::shared_ptr<LoginPacket> const& packet);
    void noteRespawnBinding(NetworkIdentifier const&, MinecraftPacketIds, std::string_view, SubClientId) noexcept;
    void observeRespawnReady(NetworkIdentifier const&, Packet const&, SubClientId) noexcept;
    [[nodiscard]] P1001OutboundDisposition outboundDisposition(NetworkIdentifier const& source);
    void rejectP1001Outbound(NetworkIdentifier const& source, SubClientId recipientSubId);
    [[nodiscard]] bool shouldAdaptOutbound(MinecraftPacketIds id) const;
    [[nodiscard]] bool processP1001InboundFrame(NetworkIdentifier const& source, std::string& packetFrame);
    void recordStage(char const* stage, NetworkIdentifier const& source);
    void recordStageDiagnostic(StageDiagnosticStage stage);
#endif

    void onConnectionClosed(NetworkIdentifier const& source) {
        auto identity = sessionIdentity(source);
        eraseIngress(identity);
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
        (void)mProtocolRoutes.erase(identity.ownerKey, identity.connectionToken);
        mMovementProbe.erase(identity.ownerKey, identity.connectionToken);
        eraseRespawnBinding(identity);
#endif
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        mLatestMovementProbe.erase(identity.ownerKey, identity.connectionToken);
#endif
        (void)mSessions.erase(identity.ownerKey, identity.connectionToken);
    }

    void onPlayerConnect(ll::event::PlayerConnectEvent& event) {
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
        recordStageDiagnostic(StageDiagnosticStage::PlayerConnectEventUncorrelated);
        recordStage("player_connect_event", event.networkIdentifier());
#endif
        auto identity = sessionIdentity(event.networkIdentifier());
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        const auto selected = SelectLatestConnection(event.networkIdentifier());
#endif
        (void)mSessions.markAuthenticated(identity.ownerKey, identity.connectionToken);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        if ((selected.protocol == 2168 &&
             selected.disposition == LatestStartGameDisposition::Convert) ||
            (selected.protocol == 2193 &&
             selected.disposition == LatestStartGameDisposition::Joining)) {
          const auto& player = event.self();
          if (player.getClientSubId() != SubClientId::PrimaryClient ||
              !BindLatestPlayerIdentity(
                  selected, {player.getUuid().asString(),
                             player.getRuntimeID().rawID})) {
            RejectLatestIngressSelection(selected);
          }
        }
#endif
    }

    void onServerTick(ll::event::ServerLevelTickEvent& event) {
        (void)mSessions.purgeExpired();
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
        sampleRespawnBindings(event.level());
        sampleMovementPositions(event.level());
#endif
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        std::vector<P2168DisconnectRequest> disconnects;
        {
            std::scoped_lock lock(mIngressMutex);
            mLatestLevelThread = std::this_thread::get_id();
            disconnects.swap(mP2168Disconnects);
        }
        for (auto& request : disconnects) DisconnectP2168Peer(std::move(request));
        auto tick = mLatestPositionTick.fetch_add(1, std::memory_order_relaxed) + 1;
        sampleLatestPositions(event.level(), tick);
#elif !MAGICSTAR_P1001_LOGIN_CANARY_BUILD
        (void)event;
#endif
    }

    void onServerStopping() {
        clearIngress();
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
        mProtocolRoutes.clear();
        mMovementProbeEnabled.store(false, std::memory_order_release);
        mMovementProbe.clear();
        clearRespawnBindings();
#endif
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        mLatestMovementProbeEnabled.store(false, std::memory_order_release);
        mLatestMovementProbe.clear();
#endif
        mSessions.clear();
    }

private:
    bool validateAbi();
    bool validateBdsImage();
    bool installHooks();
    bool uninstallHooks();
    [[nodiscard]] bool hasInstalledHooks() const;
    void purgeIngressExpired();
    void eraseIngress(SessionIdentity const& identity) noexcept;
    void clearIngress() noexcept;

    template <typename NativeHook>
    bool tryUnhook(char const* failureToken, char const* exceptionToken) {
        try {
            if (NativeHook::unhook()) {
                return true;
            }
            getSelf().getLogger().warn("{}", failureToken);
        } catch (...) {
            getSelf().getLogger().warn("{}", exceptionToken);
        }
        return false;
    }

    ll::mod::NativeMod&                                  mSelf;
    ProtocolRegistry                                     mRegistry;
    SessionMap<SessionKey>                               mSessions;
    std::vector<std::shared_ptr<ll::event::ListenerBase>> mListeners;
    std::atomic<NativeHookLifecycle>                     mHookLifecycle{NativeHookLifecycle::Inactive};
    bool                                                 mRequestHookInstalled = false;
    bool                                                 mConnectionClosedHookInstalled = false;
    bool                                                 mIngressReceiveHookInstalled = false;
    struct IngressRecord {
        std::weak_ptr<BatchedNetworkPeer> peer;
        SessionIdentity identity;
        std::uint64_t sequence;
        NetworkIdentifier::Type transport;
        int protocol;
        bool firstFrameObserved = false;
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        LatestLoginState loginState = LatestLoginState::None;
        std::shared_ptr<const NetworkIdentifier> disconnect_source;
        unsigned discarded_frame_observations = 0;
        bool prediction_observed = false;
        unsigned telemetry_outcomes_observed = 0;
        unsigned filtered_level_event_observations = 0;
        unsigned unadapted_egress_observations = 0;
        packet_adapters::P2193ResourceExchange p2193_resources;
        std::shared_ptr<const packet_adapters::P2193ItemBinding> p2193_item_binding;
        bool p2193_biomes_forwarded = false;
        bool spawnForwarded = false;
        P2193CommandCatalog p2193_command_catalog = P2193CommandCatalog::Pending;
        P2193DimensionTransition p2193_dimension_transition;
        std::optional<P2193SoundDelivery> p2193_sound_outbox;
        P2193RecipePublication p2193_recipes;
        P2168InventoryState p2168_inventory;
        std::shared_ptr<const packet_adapters::P2168RecipeCatalog> recipe_catalog;
        bool recipe_send_pending = false;
        bool movementFrameObserved = false;
        bool startGameForwarded = false;
        std::uint64_t startGameRuntimeId = 0;
        std::optional<std::int64_t> startGamePlayerUniqueId;
        std::optional<AuthenticatedPlayerIdentity> authenticated_player;
        std::optional<std::uint64_t> loadingEndTick;
        bool initialPositionReported = false;
        std::uint8_t joinSendObservations = 0;
        bool blockDefinitionsObserved = false;
        std::uint8_t inventoryObservations = 0;
        struct AttackHealth {
            std::uint64_t runtimeId;
            std::int64_t uniqueId;
            std::uint64_t tick;
            int health;
        };
        std::uint64_t attackRuntimeId = 0;
        std::uint64_t attackInputTick = 0;
        std::optional<AttackHealth> attackHealth;
        std::uint8_t attackObservations = 0;
#endif
    };
    std::mutex mIngressMutex;
    std::unordered_map<BatchedNetworkPeer const*, IngressRecord> mIngressBindings;
    std::uint64_t mIngressSequence = 0;
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    bool armLatestLogin(SessionIdentity const& identity,
                        std::shared_ptr<BatchedNetworkPeer> const& peer,
                        int expected_protocol,
                        LatestConnectionSelection& captured);
    void noteLatestMovementInput(BatchedNetworkPeer const* peer, std::uint64_t sequence) noexcept;
    void sampleLatestPositions(Level& level, std::uint64_t tick) noexcept;
    void observeLatestAttack(ll::event::PlayerAttackEvent& event) noexcept;
    std::atomic_bool mLatestLoginReady{false};
    std::atomic_bool mP2193LoginReady{false};
    bool mLatestLoginHookInstalled = false;
    bool validateLatestStartGameAbi();
    bool validateP2168StartGameAbi();
    bool validateP2168InitialWorldAbi();
    bool ValidateP2168BootstrapAbi();
    bool validateLatestResourcePacksAbi();
    bool validateLatestPlayerAuthInputAbi();
    bool validateLatestPlayerMovementAbi();
    bool validateLatestChunkAbi();
    bool validateLatestInventoryAbi();
    bool validateLatestInventoryTransactionAbi();
    bool validateLatestPlayerListAbi();
    bool validateLatestBlockRegistryAbi();
    bool MatchesLatestSelection(
        BatchedNetworkPeer const*, IngressRecord const&, LatestConnectionSelection const&
    ) const;
    NetworkPeer::DataStatus PrepareP2168IngressFrame(P2168IngressSelection const&, std::string&) noexcept;
    void MarkLatestClosing(IngressRecord&, LatestConnectionSelection const&);
    void DisconnectP2168Peer(P2168DisconnectRequest) noexcept;
    std::vector<P2168DisconnectRequest> mP2168Disconnects;
    // Caller holds mIngressMutex through the associated phase transition.
    IngressRecord* FindLatestLoginRecord(LatestConnectionSelection const&, LatestLoginState);
    // Requires mIngressMutex; shares generation and readiness checks for both transitions.
    IngressRecord* FindP2168RegistrySendRecord(SessionIdentity const&, LatestConnectionSelection const&);
    std::atomic_bool mP2168BootstrapReady{false};
    std::atomic_bool mLatestStartGameReady{false};
    bool mLatestStartGameHookInstalled = false;
    bool mLatestRosterBroadcastHookInstalled = false;
    MovementPositionProbe mLatestMovementProbe;
    std::atomic_bool mLatestMovementProbeEnabled{false};
    std::atomic_uint64_t mLatestPositionTick{0};
    std::thread::id mLatestLevelThread; // Protected by mIngressMutex, observed from actual level ticks.
#endif
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    ConnectionProtocolRoutes                              mProtocolRoutes;
    std::mutex                                            mRouteAdmissionMutex;
    [[nodiscard]] bool validateLoginCanaryAbi();
    [[nodiscard]] bool validateStartGameAdapterAbi();
    [[nodiscard]] bool validateBlockStateHashAbi();
    [[nodiscard]] bool validateBiomeAdapterAbi();
    [[nodiscard]] bool validateBossEventAdapterAbi();
    [[nodiscard]] bool validateGraphicsAdapterAbi();
    [[nodiscard]] bool validateAttributeLayerAdapterAbi();
    void verifyOutboundSnapshot(NetworkIdentifier const& source);
    void noteMovementInput(SessionIdentity const& identity);
    void sampleMovementPositions(Level& level);
    [[nodiscard]] bool validateChunkRequestAdapterAbi();
    [[nodiscard]] bool validateChunkDeliveryAbi();
    [[nodiscard]] bool validateSubChunkStorageAbi();
    [[nodiscard]] bool validateClientCacheAdapterAbi();
    [[nodiscard]] bool validatePredictionAdapterAbi();
    [[nodiscard]] bool validateDiagnosticsAdapterAbi();
    [[nodiscard]] bool validateInventoryAdapterAbi();
    [[nodiscard]] bool validateInventorySlotAbi();
    [[nodiscard]] bool validateNonAirItemAdapterAbi();
    [[nodiscard]] bool validateSoundAdapterAbi();
    [[nodiscard]] bool validateTransactionAdapterAbi();
    [[nodiscard]] bool validatePlayerAuthInputAdapterAbi();
    [[nodiscard]] bool bindNegotiatedProtocol(SessionIdentity const& identity, int protocol);
    void uninstallStageDiagnosticHooks();
    std::atomic_bool                                      mLoginCanaryReady{false};
    bool                                                  mLoginHookInstalled = false;
    std::atomic_bool                                      mStartGameAdapterReady{false};
    bool                                                  mOutboundSendHookInstalled = false;
    std::atomic_bool                                      mInventoryAdapterReady{false};
    std::atomic_bool                                      mSoundAdapterReady{false};
    std::atomic_bool                                      mTransactionAdapterReady{false};
    std::atomic_bool                                      mPlayerAuthInputAdapterReady{false};
    struct RespawnBindingRecord {
        std::string connectionToken;
        std::uint64_t sequence = 0;
        std::optional<RespawnBindingSample> startGame;
        std::optional<RespawnBindingSample> ready;
        bool reported = false;
    };
    std::mutex mRespawnBindingMutex;
    std::unordered_map<std::string, RespawnBindingRecord> mRespawnBindings;
    std::uint64_t mRespawnBindingSequence = 0;
    void sampleRespawnBindings(Level& level) noexcept;
    std::atomic_bool mRespawnBindingReady{false};
    void clearRespawnBindings();
    void eraseRespawnBinding(SessionIdentity const& identity);
    bool validateRespawnBindingAbi();
    bool validateInitialLoadingAbi();
    MovementPositionProbe                                 mMovementProbe;
    std::atomic_bool                                      mMovementProbeEnabled{false};
    std::atomic_uint64_t                                  mMovementProbeTick{0};
    std::atomic_bool                                      mOutboundSnapshotVerified{false};
    std::mutex                                            mOutboundSnapshotMutex;
    bool                                                  mOutboundBroadcastHookInstalled = false;
    std::atomic_bool                                      mChunkRequestAdapterReady{false};
    std::atomic_bool                                      mInboundBoundaryObserved{false};
    bool                                                  mInboundReceiveHookInstalled = false;
    std::array<std::atomic_uint64_t, 6>                  mStageProbeCounters{};
    std::atomic_bool                                      mStageProbeReady{false};
    bool                                                  mStageProbeInboundHookInstalled = false;
    bool                                                  mStageProbeSendHookInstalled = false;
    std::array<
        std::atomic_uint64_t,
        static_cast<std::size_t>(StageDiagnosticStage::Count)
    >                                                     mStageDiagnosticCounters{};
    std::atomic_bool                                      mStageDiagnosticReady{false};
    bool                                                  mStageDiagnosticAuthHookInstalled = false;
    bool                                                  mStageDiagnosticValidationHookInstalled = false;
    StageDiagnosticFault                                  mStageDiagnosticFault =
        StageDiagnosticFault::Unset;
#endif
};

void MagicStar::purgeIngressExpired() {
    for (auto entry = mIngressBindings.begin(); entry != mIngressBindings.end();) {
        auto peer = entry->second.peer.lock();
        if (!peer || peer.get() != entry->first) { entry = mIngressBindings.erase(entry); }
        else { ++entry; }
    }
}

void MagicStar::bindIngress(
    NetworkIdentifier const& source, std::shared_ptr<BatchedNetworkPeer> const& peer, int protocol
) noexcept {
    try {
        auto identity = sessionIdentity(source);
        std::uint64_t sequence;
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        std::shared_ptr<const NetworkIdentifier> disconnect_source;
        if (protocol == 2168) {
            disconnect_source = snapshotOutboundIdentifier(source);
            if (!disconnect_source) return;
        }
#endif
        {
            std::scoped_lock lock(mIngressMutex);
            if (mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active || !peer) { return; }
            purgeIngressExpired();
            if (mIngressBindings.contains(peer.get()) || mIngressBindings.size() >= 128) { return; }
            sequence = ++mIngressSequence;
            IngressRecord record{peer, std::move(identity), sequence, source.mType, protocol};
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
            record.disconnect_source = std::move(disconnect_source);
#endif
            mIngressBindings.emplace(peer.get(), std::move(record));
        }
        getSelf().getLogger().info(
            "MagicStar ingress status=bind sequence={} protocol={} transport={}",
            sequence, protocol, static_cast<int>(source.mType)
        );
    } catch (...) {
        // Observation failure must preserve the native request result.
    }
}

void MagicStar::observeIngress(BatchedNetworkPeer const* peer,
                               std::string_view frame
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
                               ,
                               LatestConnectionSelection const& captured
#endif
                               ) noexcept {
  try {
    std::size_t offset = 0;
    auto header =
        packet_adapters::wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || (*header >> 10) != 0) {
      return;
    }
    std::uint64_t sequence;
    int protocol;
    NetworkIdentifier::Type transport;
    {
      std::scoped_lock lock(mIngressMutex);
      if (mHookLifecycle.load(std::memory_order_acquire) !=
          NativeHookLifecycle::Active) {
        return;
      }
      purgeIngressExpired();
      auto entry = mIngressBindings.find(peer);
      if (entry == mIngressBindings.end()) {
        return;
      }
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
      if (captured.peer) {
        if (!MatchesLatestSelection(peer, entry->second, captured)) {
          return;
        }
      } else if (OwnsLatestIngress(entry->second.protocol, entry->second.loginState)) {
        return;
      }
#endif
      auto retained = entry->second.peer.lock();
      if (!retained || retained.get() != peer ||
          entry->second.firstFrameObserved) {
        return;
      }
      auto& record = entry->second;
      record.firstFrameObserved = true;
      sequence = record.sequence;
      protocol = record.protocol;
      transport = record.transport;
    }
    getSelf().getLogger().info(
        "MagicStar ingress status=frame sequence={} protocol={} packet_id={} "
        "transport={}",
        sequence, protocol, *header & 0x3ffU, static_cast<int>(transport));
  } catch (...) {
    // Packet bodies and native frame delivery remain entirely unchanged.
  }
}

void MagicStar::eraseIngress(SessionIdentity const& identity) noexcept {
    try {
        std::size_t removed = 0;
        std::array<std::uint64_t, 128> sequences{};
        {
            std::scoped_lock lock(mIngressMutex);
            for (auto entry = mIngressBindings.begin(); entry != mIngressBindings.end();) {
                if (entry->second.identity.ownerKey == identity.ownerKey
                    && entry->second.identity.connectionToken == identity.connectionToken) {
                    sequences[removed++] = entry->second.sequence;
                    entry = mIngressBindings.erase(entry);
                } else { ++entry; }
            }
            purgeIngressExpired();
        }
        for (std::size_t index = 0; index < removed; ++index) {
            getSelf().getLogger().info("MagicStar ingress status=close sequence={}", sequences[index]);
        }
    } catch (...) {}
}

void MagicStar::clearIngress() noexcept {
    try {
        std::size_t count;
        {
            std::scoped_lock lock(mIngressMutex);
            count = mIngressBindings.size();
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
            mP2168Disconnects.clear();
            auto lifecycle = mHookLifecycle.load(std::memory_order_acquire);
            if (lifecycle == NativeHookLifecycle::Active) {
                mHookLifecycle.store(NativeHookLifecycle::RemovalPending, std::memory_order_release);
            }
            mLatestLoginReady.store(false, std::memory_order_release);
            mP2193LoginReady.store(false, std::memory_order_release);
            mLatestStartGameReady.store(false, std::memory_order_release);
            mP2168BootstrapReady.store(false, std::memory_order_release);
            // Stop may precede the final network sends. Keep a live 2193 peer
            // recognizable until its transport closes, even after revocation.
            for (auto it = mIngressBindings.begin(); it != mIngressBindings.end();) {
                auto& record = it->second;
                if (lifecycle != NativeHookLifecycle::Inactive &&
                    record.protocol == 2193 && record.loginState != LatestLoginState::None &&
                    !record.peer.expired()) {
                    record.loginState = LatestLoginState::Closing;
                    ++it;
                } else {
                    it = mIngressBindings.erase(it);
                }
            }
            count -= mIngressBindings.size();
#else
            mIngressBindings.clear();
#endif
        }
        getSelf().getLogger().info("MagicStar ingress status=stop count={}", count);
    } catch (...) {}
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
bool MagicStar::IsLatestLoginProtocolReady(int protocol) const {
  if (protocol == 1001) {
    return mLatestLoginReady.load(std::memory_order_acquire);
  }
  if (protocol == 2193) {
    return mP2193LoginReady.load(std::memory_order_acquire);
  }
  return protocol == 2168 && IsLatestWorldProtocolReady(protocol);
}

bool MagicStar::IsLatestWorldProtocolReady(int protocol) const {
  switch (protocol) {
    case 1001:
      return mLatestLoginReady.load(std::memory_order_acquire) &&
             mLatestStartGameReady.load(std::memory_order_acquire);
    case 2168:
      // This publication includes the shared hooks and the separate 2168
      // contract; a 1001-specific codec failure must not change its meaning.
      return mP2168BootstrapReady.load(std::memory_order_acquire);
    default:
      return false;
  }
}

bool MagicStar::IsLatestLoginCurrent(LatestConnectionSelection const& expected,
                                     LatestLoginState expected_state) {
  std::scoped_lock lock(mIngressMutex);
  return FindLatestLoginRecord(expected, expected_state) != nullptr;
}

MagicStar::IngressRecord* MagicStar::FindLatestLoginRecord(
    LatestConnectionSelection const& expected, LatestLoginState expected_state) {
  IngressRecord* match = nullptr;
  BatchedNetworkPeer const* raw = nullptr;
  for (auto& [peer, record] : mIngressBindings) {
    if (record.identity.ownerKey != expected.connection_identity.ownerKey ||
        record.identity.connectionToken !=
            expected.connection_identity.connectionToken) {
      continue;
    }
    if (match) {
      return nullptr;
    }
    match = &record;
    raw = peer;
  }
  if (!match || !MatchesLatestSelection(raw, *match, expected) ||
      match->loginState != expected_state ||
      mHookLifecycle.load(std::memory_order_acquire) != NativeHookLifecycle::Active ||
      !IsLatestLoginProtocolReady(expected.protocol)) {
    return nullptr;
  }
  return match;
}

bool MagicStar::AcceptP2193ServerSend(LatestConnectionSelection const& expected,
                                      packet_adapters::P2193ServerSend send, std::string_view body) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  return record && record->protocol == 2193 && record->p2193_resources.acceptServerSend(send, body);
}

bool MagicStar::CanOmitP2193Registration(LatestConnectionSelection const& expected) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  // An empty offer can be confirmed before the loader dispatches its announcement.
  return record && record->protocol == 2193 &&
         (record->p2193_resources.resourcesOpen() || record->p2193_resources.stackConfirmed());
}

std::optional<std::uint64_t> MagicStar::P2193PlayNotificationRuntime(
    LatestConnectionSelection const& expected, MinecraftPacketIds packet_id) {
  std::scoped_lock lock(mIngressMutex);
  const auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record || record->protocol != 2193 || !record->p2193_resources.stackConfirmed() ||
      (!record->startGameForwarded &&
       !packet_adapters::IsP2193PackControlNotification(static_cast<std::uint32_t>(packet_id)))) {
    return std::nullopt;
  }
  if (packet_adapters::IsP2193DataDrivenUiNotification(static_cast<std::uint32_t>(packet_id)) ||
      packet_id == MinecraftPacketIds::StructureTemplateDataExportResponse ||
      packet_id == MinecraftPacketIds::NpcDialoguePacket) {
    if (!record->spawnForwarded) return std::nullopt;
    const auto session = mSessions.lookup(record->identity.ownerKey);
    if (!session || session->state != SessionState::Authenticated || session->protocol != 2193 ||
        session->connectionToken != record->identity.connectionToken) return std::nullopt;
  }
  switch (packet_id) {
    case MinecraftPacketIds::ContainerOpen:
    case MinecraftPacketIds::ContainerClose:
    case MinecraftPacketIds::ContainerSetData:
      if (!record->spawnForwarded || !record->p2193_item_binding) return std::nullopt;
      break;
    case MinecraftPacketIds::ChangeDimension:
    case MinecraftPacketIds::PlayerAction:
      if (!record->spawnForwarded) return std::nullopt;
      break;
    case MinecraftPacketIds::UpdateSoftEnum:
      if (record->p2193_command_catalog != P2193CommandCatalog::Published) return std::nullopt;
      break;
    default:
      break;
  }
  return record->startGameRuntimeId;
}

P2193SoundDelivery::Decision MagicStar::QueueP2193Sound(
    LatestConnectionSelection const& expected, Packet const& original, packet_adapters::P2193SoundPacket sound) {
  auto outgoing = std::make_unique<packet_adapters::P1001BodyPacket>(original, std::move(sound.body));
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record || record->protocol != 2193 || !record->startGameForwarded ||
      !record->p2193_resources.stackConfirmed()) return P2193SoundDelivery::Decision::Omit;
  if (!record->p2193_sound_outbox) record->p2193_sound_outbox.emplace();
  return record->p2193_sound_outbox->enqueue(std::move(sound), std::move(outgoing));
}

P2193SoundDelivery::PacketPtr MagicStar::NextP2193Sound(LatestConnectionSelection const& expected) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record || !record->p2193_sound_outbox) return {};
  return record->p2193_sound_outbox->next();
}

bool MagicStar::PublishP2193DimensionChange(
    LatestConnectionSelection const& expected, const P2193DimensionChange& change) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record || record->protocol != 2193 || !record->spawnForwarded) return false;
  record->p2193_dimension_transition.publish(change);
  return true;
}

bool MagicStar::SetP2193CommandCatalog(
    LatestConnectionSelection const& expected, P2193CommandCatalog publication) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record || record->protocol != 2193 || !record->startGameForwarded ||
      !record->p2193_resources.stackConfirmed()) return false;
  // The send callback can reenter with dependent enum updates.
  record->p2193_command_catalog = publication;
  return true;
}

void MagicStar::CompleteP2193RecipeSend(
    LatestConnectionSelection const& expected, P2193RecipePublication::CatalogPtr catalog) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (record && record->protocol == 2193) (void)record->p2193_recipes.finish(std::move(catalog));
}

P2193PreparedWorldPacket MagicStar::PrepareP2193WorldPacket(
    LatestConnectionSelection const& expected, Packet const& packet) {
  if (expected.protocol != 2193 || expected.disposition != LatestStartGameDisposition::Joining) return {};
  using Disposition = P2193WorldSendDisposition;
  const auto id = packet.getId();
  const bool needs_item_binding = IsP2193ItemBindingPacket(id);
  const bool inventory_transaction = id == MinecraftPacketIds::InventoryTransaction;
  const bool legacy_telemetry = id == MinecraftPacketIds::LegacyTelemetryEvent;
  const bool attribute_layer = id == MinecraftPacketIds::ClientboundAttributeLayerSyncPacket;
  const bool recipe_directory = id == MinecraftPacketIds::CraftingData;
  const bool recipe_unlocks = id == MinecraftPacketIds::UnlockedRecipes;
  const bool gameplay_feedback = needs_item_binding || inventory_transaction || legacy_telemetry ||
                                 attribute_layer || IsP2193BlockUpdatePacket(id) ||
                                 id == MinecraftPacketIds::ItemStackResponse;
  auto awaitingPacket = [&]() -> IngressRecord* {
    auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
    if (!record) return nullptr;
    if (gameplay_feedback) return record;
    if (!record->p2193_resources.stackConfirmed()) return nullptr;
    // Structure registries and the initial roster can precede StartGame.
    if (id == MinecraftPacketIds::DimensionDataPacket || id == MinecraftPacketIds::JigsawStructureDataPacket ||
        id == MinecraftPacketIds::VoxelShapesPacket ||
        id == MinecraftPacketIds::SyncWorldClocks || id == MinecraftPacketIds::PlayerList) return record;
    if (!record->startGameForwarded) return id == MinecraftPacketIds::StartGame ? record : nullptr;
    if (IsP2193NativeWorldEnvironmentPacket(id) || IsP2193ActorPacket(id) ||
        IsP2193NativeMovementPacket(id) ||
        id == MinecraftPacketIds::SyncActorProperty || id == MinecraftPacketIds::PlayerSkin ||
        id == MinecraftPacketIds::NetworkChunkPublisherUpdate ||
        id == MinecraftPacketIds::ChunkRadiusUpdated) return record;
    if (!record->p2193_item_binding) return id == MinecraftPacketIds::ItemRegistryPacket ? record : nullptr;
    if (!record->p2193_biomes_forwarded) return id == MinecraftPacketIds::BiomeDefinitionList ? record : nullptr;
    if (id == MinecraftPacketIds::StartGame || id == MinecraftPacketIds::ItemRegistryPacket ||
        id == MinecraftPacketIds::BiomeDefinitionList) return nullptr;
    return record;
  };
  std::uint64_t runtimeId = 0;
  std::shared_ptr<const packet_adapters::P2193ItemBinding> item_binding;
  P2193RecipePublication::CatalogPtr catalog;
  {
    std::scoped_lock lock(mIngressMutex);
    const auto* record = awaitingPacket();
    if (!record) return {};
    runtimeId = record->startGameRuntimeId;
    // Inventory can begin before PlayerSpawn, once its registry is published.
    if (gameplay_feedback &&
        (!record->p2193_resources.stackConfirmed() || !record->startGameForwarded ||
         (needs_item_binding && !record->p2193_item_binding))) return {Disposition::Skip, {}};
    if (needs_item_binding || inventory_transaction || legacy_telemetry) item_binding = record->p2193_item_binding;
    if (recipe_directory || recipe_unlocks) {
      auto published = record->p2193_recipes.snapshot();
      if (!published || (recipe_unlocks && !*published)) return {Disposition::Skip, {}};
      catalog = std::move(*published);
    }
  }

  BinaryStream native;
  packet.write(native);
  std::string converted;
  std::shared_ptr<const packet_adapters::P2193ItemBinding> binding;
  P2193RecipePublication::CatalogPtr next_catalog;
  using ChunkStatus = packet_adapters::P2225ChunkConversionStatus;
  switch (id) {
    case MinecraftPacketIds::LegacyTelemetryEvent:
      if (packet_adapters::ConvertP2225LegacyTelemetryToP2193(native.mBuffer, item_binding.get(), converted) !=
          packet_adapters::P2168TelemetryStatus::Converted) return {Disposition::Skip, {}};
      break;
    case MinecraftPacketIds::ClientboundAttributeLayerSyncPacket: {
      using Status = packet_adapters::P2168AttributeLayerStatus;
      const auto status = packet_adapters::ConvertP2225AttributeLayerToP2193(native.mBuffer, converted);
      if (status != Status::kConverted && status != Status::kConvertedWithOmissions)
        return {Disposition::Skip, {}};
      break;
    }
    case MinecraftPacketIds::DimensionDataPacket:
      if (packet_adapters::ConvertP2225DimensionDataToP2193(native.mBuffer, converted) !=
          packet_adapters::P2193DimensionDataStatus::Converted) return {};
      break;
    case MinecraftPacketIds::UpdateTrade:
    case MinecraftPacketIds::UpdateEquip:
    case MinecraftPacketIds::TrimData: {
      using namespace packet_adapters;
      const bool valid = id == MinecraftPacketIds::UpdateTrade
          ? ValidateP2193UpdateTrade(native.mBuffer, *item_binding)
          : id == MinecraftPacketIds::UpdateEquip
              ? ValidateP2193UpdateEquip(native.mBuffer, *item_binding)
              : ValidateP2193TrimData(native.mBuffer, *item_binding);
      if (!valid) return {Disposition::Skip, {}};
      converted = std::move(native.mBuffer);
      break;
    }
    case MinecraftPacketIds::CraftingData: {
      using Status = packet_adapters::P2225InventoryConversionStatus;
      auto next = catalog ? std::make_shared<packet_adapters::P2193RecipeCatalog>(*catalog)
                          : std::make_shared<packet_adapters::P2193RecipeCatalog>();
      const auto status = packet_adapters::ConvertP2225CraftingDataToP2193(
          native.mBuffer, *item_binding, converted, *next);
      if (status == Status::Unsupported) return {Disposition::Skip, {}};
      if (status != Status::Converted) return {};
      next_catalog = std::move(next);
      break;
    }
    case MinecraftPacketIds::UnlockedRecipes: {
      using Status = packet_adapters::P2225InventoryConversionStatus;
      const auto status = packet_adapters::ConvertP2225RecipeUnlocksToP2193(native.mBuffer, *catalog, converted);
      if (status == Status::Unsupported) return {Disposition::Skip, {}};
      if (status != Status::Converted) return {};
      break;
    }
    case MinecraftPacketIds::CreativeContent: {
      using Status = packet_adapters::P2225InventoryConversionStatus;
      const auto status = packet_adapters::ConvertP2225CreativeContentToP2193(
          native.mBuffer, converted, *item_binding);
      if (status == Status::Unsupported) return {Disposition::Skip, {}};
      if (status != Status::Converted) return {};
      break;
    }
    case MinecraftPacketIds::InventoryTransaction: {
      using Status = packet_adapters::P2193InventoryStatus;
      const auto status = item_binding
          ? packet_adapters::ConvertP2225InventoryTransactionToP2193(native.mBuffer, converted, *item_binding)
          : packet_adapters::ConvertP2225BootstrapInventoryTransactionToP2193(native.mBuffer, converted);
      if (status == Status::Unsupported) return {Disposition::Skip, {}};
      if (status != Status::Converted) return {};
      break;
    }
    case MinecraftPacketIds::StartGame: {
      if (packet_adapters::ConvertP2225VanillaStartGameToP2193(native.mBuffer, converted, Sha256Lowercase) !=
          packet_adapters::StartGameConversionStatus::Converted) return {};
      // The validated StartGame prefix carries the native runtime ID in both versions.
      std::size_t offset = 0;
      (void)packet_adapters::wire::readVarUInt<std::uint64_t>(converted, offset);
      auto announcedId = packet_adapters::wire::readVarUInt<std::uint64_t>(converted, offset);
      if (!announcedId || *announcedId == 0) return {};
      runtimeId = *announcedId;
      break;
    }
    case MinecraftPacketIds::ItemRegistryPacket: {
      packet_adapters::P2193PreparedItemRegistry registry;
      if (packet_adapters::PrepareP2193ItemRegistry(native.mBuffer, Sha256Lowercase, registry) !=
          packet_adapters::ItemRegistryStatus::Converted) return {};
      converted = std::move(registry.body);
      binding = std::move(registry.binding);
      break;
    }
    case MinecraftPacketIds::BiomeDefinitionList:
      // Both releases serialize the same complete vanilla biome catalogue.
      if (native.mBuffer.size() != 7667 || Sha256Lowercase(native.mBuffer) !=
          "6c444ef1401a2a7f0dcd1de4eb744b9235b8bd578035f626562e48f732a0fb69") return {};
      converted = std::move(native.mBuffer);
      break;
    case MinecraftPacketIds::AvailableActorIDList:
      if (!packet_adapters::ConvertP2225ActorCatalogToP2193(native.mBuffer, converted, Sha256Lowercase))
        return {};
      break;
    case MinecraftPacketIds::SyncActorProperty:
      if (!packet_adapters::IsP2193VanillaActorProperty(native.mBuffer, Sha256Lowercase)) return {};
      converted = std::move(native.mBuffer);
      break;
    case MinecraftPacketIds::PlayerList:
      // 2193 and 2168 share the placement of PlayFabID in the skin record.
      if (packet_adapters::ConvertP2225PlayerListToP2168(native.mBuffer, converted) !=
          packet_adapters::PlayerListConversionStatus::Converted) return {};
      break;
    case MinecraftPacketIds::PlayerSkin:
      if (packet_adapters::ConvertP2225PlayerSkinToP2168(native.mBuffer, converted) !=
          packet_adapters::P2168PlayerSkinStatus::kConverted) return {};
      break;
    case MinecraftPacketIds::Respawn: {
      const auto respawn = packet_adapters::ReadBootstrapRespawn(native.mBuffer);
      if (!respawn || respawn->state > 1 ||
          (respawn->player_runtime_id != 0 && respawn->player_runtime_id != runtimeId)) return {};
      converted = std::move(native.mBuffer);
      break;
    }
    case MinecraftPacketIds::FullChunkData:
      if (packet_adapters::ConvertP2225LevelChunkToP2193(native.mBuffer, converted) !=
          ChunkStatus::Converted) return {};
      break;
    case MinecraftPacketIds::SubChunkPacket:
      if (packet_adapters::ConvertP2225SubChunkToP2193(native.mBuffer, converted) !=
          ChunkStatus::Converted) return {};
      break;
    case MinecraftPacketIds::AddActor:
      if (packet_adapters::ConvertP2225AddActorToP2193(native.mBuffer, converted) !=
          packet_adapters::P2225ActorDataConversionStatus::Converted) return {};
      break;
    case MinecraftPacketIds::SetActorData:
      if (packet_adapters::ConvertP2225ActorDataToP2193(native.mBuffer, converted) !=
          packet_adapters::P2225ActorDataConversionStatus::Converted) return {};
      break;
    case MinecraftPacketIds::AddPlayer:
    case MinecraftPacketIds::AddItemActor: {
      using Status = packet_adapters::P2225ActorDataConversionStatus;
      const auto status = id == MinecraftPacketIds::AddPlayer
          ? packet_adapters::ConvertP2225AddPlayerToP2193(native.mBuffer, converted, *item_binding)
          : packet_adapters::ConvertP2225AddItemActorToP2193(native.mBuffer, converted, *item_binding);
      if (status == Status::Unsupported) return {Disposition::Skip, {}};
      if (status != Status::Converted) return {};
      break;
    }
    case MinecraftPacketIds::PlayerEquipment:
    case MinecraftPacketIds::MobArmorEquipment:
    case MinecraftPacketIds::InventoryContent:
    case MinecraftPacketIds::InventorySlot: {
      using Status = packet_adapters::P2193InventoryStatus;
      const auto status = packet_adapters::ConvertP2225ItemTransportBodyToP2193(
          static_cast<std::uint32_t>(id), native.mBuffer, converted, *item_binding);
      if (status == Status::Unsupported) return {Disposition::Skip, {}};
      if (status != Status::Converted) return {};
      break;
    }
    case MinecraftPacketIds::UpdateBlock:
    case MinecraftPacketIds::UpdateBlockSynced:
    case MinecraftPacketIds::UpdateSubChunkBlocks: {
      using Status = packet_adapters::P2225ChunkConversionStatus;
      const auto status = packet_adapters::detail::ConvertBlockUpdate<
          packet_adapters::detail::P2193ChunkTarget>(
              static_cast<std::uint32_t>(id), native.mBuffer, converted);
      if (status == Status::Unsupported) return {Disposition::Skip, {}};
      if (status != Status::Converted) return {};
      break;
    }
    case MinecraftPacketIds::ActorEvent: {
      using Status = packet_adapters::P2193InventoryStatus;
      const auto status = packet_adapters::ConvertP2225ActorEventToP2193(
          native.mBuffer, converted, *item_binding);
      if (status == Status::Unsupported) return {Disposition::Skip, {}};
      if (status != Status::Converted) return {};
      break;
    }
    case MinecraftPacketIds::CompletedUsingItem: {
      using Status = packet_adapters::P2193InventoryStatus;
      const auto status = packet_adapters::ConvertP2225CompletedUsingItemToP2193(
          native.mBuffer, converted, *item_binding);
      if (status == Status::Unsupported) return {Disposition::Skip, {}};
      if (status != Status::Converted) return {};
      break;
    }
    case MinecraftPacketIds::ItemStackResponse: {
      using Status = packet_adapters::P2193InventoryStatus;
      const auto status = packet_adapters::ValidateP2225StackResponseForP2193(native.mBuffer);
      if (status == Status::Unsupported) return {Disposition::Skip, {}};
      if (status != Status::Converted) return {};
      converted = std::move(native.mBuffer);
      break;
    }
    case MinecraftPacketIds::Animate:
      // The older presentation has a single swing for both source hands.
      if (packet_adapters::convertP2225AnimateToP1001(native.mBuffer, converted) !=
          packet_adapters::AnimateConversionStatus::Converted) return {};
      break;
    case MinecraftPacketIds::PlayStatus:
      if (native.mBuffer != std::string_view("\0\0\0\x03", 4)) return {};
      converted = std::move(native.mBuffer);
      break;
    case MinecraftPacketIds::NetworkChunkPublisherUpdate:
    case MinecraftPacketIds::ChunkRadiusUpdated:
    case MinecraftPacketIds::JigsawStructureDataPacket:
    case MinecraftPacketIds::VoxelShapesPacket:
    case MinecraftPacketIds::SyncWorldClocks:
    case MinecraftPacketIds::TakeItemActor:
    case MinecraftPacketIds::PlayerHotbar:
      converted = std::move(native.mBuffer);
      break;
    default:
      if (!IsP2193NativeWorldEnvironmentPacket(id) && !IsP2193ActorPacket(id) &&
          !IsP2193NativeMovementPacket(id)) return {};
      converted = std::move(native.mBuffer);
      break;
  }
  auto outgoing = std::make_unique<packet_adapters::P1001BodyPacket>(packet, std::move(converted));
  {
    std::scoped_lock lock(mIngressMutex);
    auto* record = awaitingPacket();
    if (!record) return {};
    if (needs_item_binding && record->p2193_item_binding != item_binding) return {};
    if ((inventory_transaction || legacy_telemetry) && record->p2193_item_binding != item_binding)
      return {Disposition::Skip, {}};
    if (recipe_directory && !record->p2193_recipes.begin(catalog)) return {Disposition::Skip, {}};
    if (recipe_unlocks && record->p2193_recipes.snapshot() != std::optional{catalog})
      return {Disposition::Skip, {}};
    // Native send may immediately reenter for the next packet on this generation.
    if (id == MinecraftPacketIds::StartGame) {
      if (record->authenticated_player &&
          record->authenticated_player->runtime_id != runtimeId) return {};
      record->startGameRuntimeId = runtimeId;
      record->startGameForwarded = true;
    } else if (id == MinecraftPacketIds::ItemRegistryPacket) {
      record->p2193_item_binding = std::move(binding);
    } else if (id == MinecraftPacketIds::BiomeDefinitionList) {
      record->p2193_biomes_forwarded = true;
    } else if (id == MinecraftPacketIds::PlayStatus) {
      record->spawnForwarded = true;
    }
  }
  return {Disposition::Forward, std::move(outgoing), std::move(next_catalog)};
}

LatestConnectionSelection MagicStar::CaptureLatestIngressSelection(
    BatchedNetworkPeer const* peer) {
  std::scoped_lock lock(mIngressMutex);
  LatestConnectionSelection captured;
  auto entry = mIngressBindings.find(peer);
  if (entry == mIngressBindings.end()) {
    return captured;
  }
  auto const& record = entry->second;
  if (!OwnsLatestIngress(record.protocol, record.loginState)) {
    return captured;
  }
  auto retained = record.peer.lock();
  if (!retained || retained.get() != peer ||
      record.peer.owner_before(retained) ||
      retained.owner_before(record.peer)) {
    return captured;
  }
  captured.protocol = record.protocol;
  captured.sequence = record.sequence;
  captured.connection_identity = record.identity;
  captured.peer = std::move(retained);
  captured.disposition = LatestStartGameDisposition::Reject;
  return captured;
}

bool MagicStar::armLatestLogin(SessionIdentity const& identity,
                               std::shared_ptr<BatchedNetworkPeer> const& peer,
                               int expected_protocol,
                               LatestConnectionSelection& captured) {
  captured = {};
  std::scoped_lock lock(mIngressMutex);
  if (!peer) {
    return false;
  }
  purgeIngressExpired();
  auto entry = mIngressBindings.find(peer.get());
  if (entry == mIngressBindings.end()) {
    return false;
  }
  auto& record = entry->second;
  auto retained = record.peer.lock();
  if (!retained || retained.get() != peer.get() ||
      record.peer.owner_before(peer) || peer.owner_before(record.peer) ||
      record.identity.ownerKey != identity.ownerKey ||
      record.identity.connectionToken != identity.connectionToken ||
      record.protocol != expected_protocol) {
    return false;
  }
  captured.protocol = record.protocol;
  captured.sequence = record.sequence;
  captured.peer = peer;
  captured.connection_identity = record.identity;
  captured.disposition = LatestStartGameDisposition::Reject;
  if (record.loginState != LatestLoginState::None ||
      mHookLifecycle.load(std::memory_order_acquire) !=
          NativeHookLifecycle::Active ||
      !IsLatestLoginProtocolReady(expected_protocol)) {
    return false;
  }
  for (auto const& [boundPeer, bound] : mIngressBindings) {
    if (boundPeer != peer.get() &&
        bound.identity.ownerKey == identity.ownerKey &&
        bound.identity.connectionToken == identity.connectionToken) {
      return false;
    }
  }
  // SessionMap takes its own lock; no caller takes these locks in reverse
  // order.
  if (mSessions.begin(identity.ownerKey, expected_protocol,
                      identity.connectionToken) !=
      SessionInsertResult::Inserted) {
    return false;
  }
  record.loginState = LatestLoginState::AwaitingLogin;
  captured.disposition = LatestStartGameDisposition::Negotiating;
  return true;
}

NetworkPeer::DataStatus MagicStar::prepareLatestIngressFrame(
    BatchedNetworkPeer const* peer, std::string& frame,
    LatestConnectionSelection const& captured) noexcept {
  using DataStatus = NetworkPeer::DataStatus;
  try {
    std::uint64_t sequence = 0;
    bool accepted = false;
    bool resourceResponse = false;
    bool firstMovement = false;
    bool movementConverted = false;
    bool movementRejected = false;
    bool positionRejected = false;
    bool chunkRejected = false;
    bool inventoryObserved = false;
    std::uint32_t inventoryPacketId = 0;
    auto inventoryStatus =
        packet_adapters::ItemStackRequestConversionStatus::Unsupported;
    packet_adapters::P1001ItemStackRequestDiagnostics inventoryCounts;
    auto transactionStatus =
        packet_adapters::P2225InventoryConversionStatus::Unsupported;
    std::uint32_t chunkPacketId = 0;
    auto chunkStatus = packet_adapters::P2225ChunkConversionStatus::Malformed;
    auto movementStatus =
        packet_adapters::PlayerAuthInputConversionStatus::Malformed;
    auto positionStatus =
        packet_adapters::PlayerMovementConversionStatus::Malformed;
    auto originalSize = frame.size();
    {
      std::unique_lock lock(mIngressMutex);
      auto entry = mIngressBindings.find(peer);
      if (!captured.peer) {
        return entry == mIngressBindings.end() ||
                       !OwnsLatestIngress(entry->second.protocol, entry->second.loginState)
                   ? DataStatus::HasData
                    : DataStatus::NoData;
      }
      if (entry == mIngressBindings.end() ||
          !MatchesLatestSelection(peer, entry->second, captured)) {
        // A read can finish after the captured generation has been replaced.
        return DataStatus::NoData;
      }
      auto& record = entry->second;
      auto retained = record.peer.lock();
      sequence = record.sequence;
      std::size_t offset = 0;
      auto header =
          packet_adapters::wire::readVarUInt<std::uint32_t>(frame, offset);
      if (record.loginState == LatestLoginState::AwaitingLogin) {
        if (mHookLifecycle.load(std::memory_order_acquire) ==
                NativeHookLifecycle::Active &&
            IsLatestLoginProtocolReady(record.protocol) && header &&
            *header == 1) {
          auto prefix = packet_adapters::InspectLoginPrefix(frame, record.protocol);
          if (prefix.status == packet_adapters::LoginFrameStatus::Ready) {
            record.loginState = LatestLoginState::Prepared;
            packet_adapters::SharedWriteLoginProtocolVersion(
                frame, prefix, kCanonicalProtocol);
            lock.unlock();
            getSelf().getLogger().info(
                "MagicStar latest_login stage=prepared sequence={} protocol={} "
                "native_protocol={}",
                sequence, captured.protocol, kCanonicalProtocol);
            return DataStatus::HasData;
          }
        }
        lock.unlock();
        RejectLatestIngressSelection(captured);
        return DataStatus::BrokenData;
      }
      if (record.protocol == 2193) {
        if (record.loginState == LatestLoginState::Closing) return DataStatus::BrokenData;
        if (header && FindLatestLoginRecord(captured, LatestLoginState::Forwarded)) {
          const auto body = std::string_view(frame).substr(offset);
          auto action = record.p2193_resources.receive(*header, body);
          if (action != packet_adapters::P2193ClientAction::Reject) {
            if (action == packet_adapters::P2193ClientAction::ForwardWithoutCache) {
              // This join phase has no validated chunk blob mapping.
              frame[offset] = 0;
            }
            return DataStatus::HasData;
          }
          const auto wire_id = *header & 0x3ffU;
          if (DiscardP2193ForwardedRequest(wire_id)) return DataStatus::NoData;
          const bool camera_request = packet_adapters::IsP2193CameraRequest(wire_id);
          const bool connection_control = wire_id == 5 || wire_id == 115;
          if (connection_control || wire_id == 92 || wire_id == 155 || wire_id == 342 ||
              wire_id == 350 || camera_request) {
            if (*header != wire_id) return DataStatus::NoData;
            const auto session = mSessions.lookup(record.identity.ownerKey);
            if (!session || session->protocol != 2193 ||
                session->connectionToken != record.identity.connectionToken) return DataStatus::NoData;
            if (connection_control) {
              if (session->state != SessionState::LoginForwarded &&
                  session->state != SessionState::Authenticated) return DataStatus::NoData;
              if (wire_id == 5)
                return packet_adapters::ValidateP2193Disconnect(body) ? DataStatus::HasData : DataStatus::NoData;
              packet_adapters::BootstrapControlFrame control;
              // Preserve the native timestamp because the reader applies its own unit conversion.
              return packet_adapters::InspectBootstrapControlFrame(frame, control) ==
                             packet_adapters::BootstrapControlStatus::kValidated
                  ? DataStatus::HasData : DataStatus::NoData;
            }
            if (session->state != SessionState::Authenticated) return DataStatus::NoData;
            if (camera_request) {
              return record.spawnForwarded && record.startGameForwarded &&
                             record.startGameRuntimeId != 0 && record.p2193_resources.stackConfirmed() &&
                             packet_adapters::ValidateP2193CameraRequest(frame)
                         ? DataStatus::HasData : DataStatus::NoData;
            }
            return record.authenticated_player &&
                           packet_adapters::ValidateP2168PlayerServiceRequest(wire_id, body)
                       ? DataStatus::HasData : DataStatus::NoData;
          }
          const bool world_edit = packet_adapters::IsP2193WorldEditRequest(wire_id);
          const bool education = packet_adapters::IsP2193EducationRequest(wire_id);
          const bool permission_request = wire_id == 184 || wire_id == 185;
          if (wire_id == 74 || wire_id == 93 || wire_id == 138 || wire_id == 152 || wire_id == 154 ||
              wire_id == 315 || wire_id == 351 || world_edit || education || permission_request) {
            if (*header != wire_id || !record.p2193_resources.stackConfirmed() ||
                !record.startGameForwarded || !record.authenticated_player ||
                record.authenticated_player->runtime_id != record.startGameRuntimeId) return DataStatus::NoData;
            const auto authenticated = [&](const IngressRecord& candidate) {
              const auto session = mSessions.lookup(candidate.identity.ownerKey);
              return session && session->protocol == 2193 && session->state == SessionState::Authenticated &&
                     session->connectionToken == candidate.identity.connectionToken;
            };
            if (!authenticated(record)) return DataStatus::NoData;
            if (!record.spawnForwarded &&
                (world_edit || permission_request || wire_id == 93 || wire_id == 138 || wire_id == 351))
              return DataStatus::NoData;
            if (wire_id == 74) {
              return packet_adapters::InspectP2193BossEvent(body) == packet_adapters::P2193BossEventKind::Request
                  ? DataStatus::HasData : DataStatus::NoData;
            }
            if (wire_id == 351) {
              return packet_adapters::ValidateP2193FurnaceOptions(body) ? DataStatus::HasData : DataStatus::NoData;
            }
            if (education) {
              return packet_adapters::ValidateP2193EducationRequest(wire_id, body)
                  ? DataStatus::HasData : DataStatus::NoData;
            }
            if (wire_id != 93 && wire_id != 315) {
              return packet_adapters::ValidateP2168PlayerRequest(wire_id, body, record.startGameRuntimeId)
                  ? DataStatus::HasData : DataStatus::NoData;
            }
            const auto player = *record.authenticated_player;
            if (wire_id == 93 && (body.size() < 16 ||
                packet_adapters::detail::p2225RosterPackUuid(body.substr(0, 16)) != player.uuid))
              return DataStatus::NoData;
            // Large appearance and diagnostic records can be converted outside the ingress lock.
            lock.unlock();
            std::string converted;
            const bool valid = wire_id == 93
                ? packet_adapters::ConvertP2168PlayerSkinToP2225(body, converted) ==
                      packet_adapters::P2168PlayerSkinStatus::kConverted
                : packet_adapters::ConvertP2193DiagnosticsToP2225(body, converted);
            if (!valid) return DataStatus::NoData;
            converted.insert(0, frame, 0, offset);
            lock.lock();
            const auto* current = FindLatestLoginRecord(captured, LatestLoginState::Forwarded);
            if (!current || current->authenticated_player != player || !authenticated(*current))
              return DataStatus::NoData;
            frame.swap(converted);
            return DataStatus::HasData;
          }
          if (packet_adapters::IsP2193EarlyPackControlRequest(*header) &&
              (record.p2193_resources.resourcesOpen() || record.p2193_resources.stackConfirmed())) {
            return packet_adapters::ValidateP2193PackControlRequest(*header, body)
                ? DataStatus::HasData : DataStatus::NoData;
          }
          const bool pack_setting = packet_adapters::IsP2193PlayPackControlRequest(*header);
          const bool block_actor_data = *header == 56;
          const bool data_driven_ui = packet_adapters::IsP2193DataDrivenUiRequest(*header);
          const bool chat_or_command = packet_adapters::IsP2193ChatCommandRequest(*header);
          const bool player_control = packet_adapters::IsP2193PlayerControlRequest(*header);
          if (*header <= 0x3ffU && record.startGameForwarded &&
              record.startGameRuntimeId != 0 && record.p2193_resources.stackConfirmed() &&
              (chat_or_command || player_control || pack_setting || block_actor_data ||
               data_driven_ui || packet_adapters::IsP2193SharedPlayRequest(*header))) {
            const auto session = mSessions.lookup(record.identity.ownerKey);
            if (!session || session->protocol != 2193 ||
                session->state != SessionState::Authenticated ||
                session->connectionToken != record.identity.connectionToken) return DataStatus::NoData;
            if ((chat_or_command || player_control || pack_setting || block_actor_data || data_driven_ui ||
                 *header == 47 || *header == 123 || *header == 307) &&
                !record.spawnForwarded) return DataStatus::NoData;
            bool valid;
            if (chat_or_command) valid = packet_adapters::ValidateP2193ChatCommandRequest(*header, body);
            else if (player_control) valid = packet_adapters::ValidateP2193PlayerControlRequest(
                *header, body, record.startGameRuntimeId);
            else if (pack_setting) valid = packet_adapters::ValidateP2193PackControlRequest(*header, body);
            else if (block_actor_data) valid = packet_adapters::ValidateP2193BlockActorData(body);
            else if (data_driven_ui) valid = packet_adapters::ValidateP2193DataDrivenUiRequest(*header, body);
            else valid = packet_adapters::ValidateP2193SharedPlayRequest(*header, body);
            return valid ? DataStatus::HasData : DataStatus::NoData;
          }
          if (record.p2193_biomes_forwarded && *header <= 0x3ffU) {
            const auto id = static_cast<MinecraftPacketIds>(*header);
            switch (id) {
              case MinecraftPacketIds::SubChunkRequestPacket:
                if (packet_adapters::ValidateSubChunkRequestBody(body)) return DataStatus::HasData;
                break;
              case MinecraftPacketIds::Respawn: {
                const auto respawn = packet_adapters::ReadBootstrapRespawn(body);
                if (respawn && respawn->state == 2 &&
                    respawn->player_runtime_id == record.startGameRuntimeId) return DataStatus::HasData;
                break;
              }
              case MinecraftPacketIds::PlayerAuthInputPacket: {
                if (!record.spawnForwarded) break;
                using Status = packet_adapters::PlayerMovementInputStatus;
                const auto movement = packet_adapters::inspectP2225PlayerMovementInputBody(body);
                if (movement == Status::Valid) return DataStatus::HasData;
                if (movement == Status::Malformed) break;
              }
              [[fallthrough]];
              case MinecraftPacketIds::InventoryTransaction:
              case MinecraftPacketIds::ItemStackRequest:
              case MinecraftPacketIds::PlayerEquipment: {
                if (!record.spawnForwarded) break;
                const auto authenticated = [&] {
                  const auto session = mSessions.lookup(captured.connection_identity.ownerKey);
                  return session && session->protocol == 2193 &&
                         session->state == SessionState::Authenticated &&
                         session->connectionToken == captured.connection_identity.connectionToken;
                };
                const auto binding = record.p2193_item_binding;
                const auto runtime = record.startGameRuntimeId;
                const auto simulation = mLatestLevelThread;
                if (!binding || !authenticated()) return DataStatus::NoData;
                const auto ownsInput = [&] {
                  const auto* current = FindLatestLoginRecord(captured, LatestLoginState::Forwarded);
                  return current && current->p2193_item_binding == binding &&
                         current->startGameRuntimeId == runtime && authenticated();
                };
                const auto blockAtPlayer = [&](const std::array<std::int32_t, 3>& coordinates)
                    -> std::optional<std::uint32_t> {
                  // Use the authenticated player's loaded world to recover the
                  // native source of any many-to-one display projection.
                  if (std::this_thread::get_id() != simulation) return std::nullopt;
                  {
                    std::scoped_lock check(mIngressMutex);
                    if (mLatestLevelThread != simulation || !ownsInput()) return std::nullopt;
                  }
                  auto level = ll::service::getLevel();
                  if (!level) return std::nullopt;
                  auto player = level->getRuntimePlayer(ActorRuntimeID{runtime});
                  if (!player) return std::nullopt;
                  auto& source = player->getDimensionBlockSource();
                  const BlockPos position{coordinates[0], coordinates[1], coordinates[2]};
                  if (!source.hasChunksAt(position, 0, true)) return std::nullopt;
                  return static_cast<std::uint32_t>(source.getBlock(position).mNetworkId);
                };
                std::string converted;
                // Native item and block resolution can reenter game code.
                lock.unlock();
                using Status = packet_adapters::P2193InventoryStatus;
                Status status;
                if (id == MinecraftPacketIds::PlayerEquipment) {
                  status = packet_adapters::ConvertP2193EquipmentBodyToP2225(
                      body, converted, runtime, *binding, resolveLatestStackRequestItem);
                } else if (id == MinecraftPacketIds::ItemStackRequest) {
                  status = packet_adapters::ConvertP2193StackRequestToP2225(
                      body, converted, *binding, ResolveLatestNamedItem);
                } else {
                  const packet_adapters::P2193InteractionAccess access{
                      *binding, resolveLatestStackRequestItem, blockAtPlayer, ResolveLatestNamedItem};
                  status = id == MinecraftPacketIds::InventoryTransaction
                      ? packet_adapters::ConvertP2193TransactionToP2225(body, converted, access)
                      : packet_adapters::ConvertP2193GameplayInputToP2225(body, converted, access);
                }
                lock.lock();
                if (!ownsInput() || status == Status::Unsupported) return DataStatus::NoData;
                if (status != Status::Converted) break;
                std::string native(frame.substr(0, offset));
                native.append(converted);
                frame.swap(native);
                return DataStatus::HasData;
              }
              case MinecraftPacketIds::PlayerAction: {
                if (!record.spawnForwarded) break;
                const auto action = packet_adapters::ReadP2225PlayerActionBody(body);
                if (!action) break;
                if (action->runtime_id != record.startGameRuntimeId || !action->clientAction())
                  return DataStatus::NoData;
                return DataStatus::HasData;
              }
              case MinecraftPacketIds::ClientMovementPredictionSyncPacket:
                if (record.spawnForwarded &&
                    packet_adapters::ValidateP2225MovementPredictionSyncBody(body))
                  return DataStatus::HasData;
                break;
              case MinecraftPacketIds::Animate: {
                if (!record.spawnForwarded) break;
                std::string converted;
                if (packet_adapters::ConvertP2168AnimateFrameToP2225(frame, converted) !=
                    packet_adapters::AnimateConversionStatus::Converted) break;
                std::size_t runtime_offset = 1;
                const auto runtime = packet_adapters::wire::readVarUInt<std::uint64_t>(body, runtime_offset);
                if (runtime != record.startGameRuntimeId) return DataStatus::NoData;
                frame.swap(converted);
                return DataStatus::HasData;
              }
              case MinecraftPacketIds::Interact:
              case MinecraftPacketIds::RequestChunkRadius:
              case MinecraftPacketIds::SetLocalPlayerAsInit:
              case MinecraftPacketIds::ServerboundLoadingScreenPacket: {
                packet_adapters::BootstrapControlFrame control;
                if (packet_adapters::InspectBootstrapControlFrame(frame, control) !=
                    packet_adapters::BootstrapControlStatus::kValidated) break;
                if (id == MinecraftPacketIds::RequestChunkRadius) return DataStatus::HasData;
                if (id == MinecraftPacketIds::Interact && record.spawnForwarded)
                  return DataStatus::HasData;
                if (id == MinecraftPacketIds::SetLocalPlayerAsInit && record.spawnForwarded &&
                    control.player_runtime_id == record.startGameRuntimeId) return DataStatus::HasData;
                if (id == MinecraftPacketIds::ServerboundLoadingScreenPacket &&
                    control.loading_screen_type.value_or(0) > 0) {
                  return record.p2193_dimension_transition.acceptLoadingScreen(
                      *control.loading_screen_type, control.loading_screen_id)
                      ? DataStatus::HasData : DataStatus::NoData;
                }
                break;
              }
              case MinecraftPacketIds::Login:
              case MinecraftPacketIds::ClientToServerHandshake:
              case MinecraftPacketIds::ResourcePackClientResponse:
              case MinecraftPacketIds::ResourcePackChunkRequest:
              case MinecraftPacketIds::ClientCacheStatus:
              case MinecraftPacketIds::RequestNetworkSettings:
                break;
              default: {
                if (!record.spawnForwarded) break;
                const auto session = mSessions.lookup(record.identity.ownerKey);
                if (session && session->state == SessionState::Authenticated &&
                    session->protocol == 2193 && session->connectionToken == record.identity.connectionToken) {
                  return DataStatus::NoData;
                }
                break;
              }
            }
          }
        }
        lock.unlock();
        RejectLatestIngressSelection(captured);
        getSelf().getLogger().info("MagicStar p2193_join stage=ingress_rejected sequence={} packet_id={}",
                                  sequence, header.value_or(0) & 0x3ffU);
        return DataStatus::BrokenData;
      }
      if (record.protocol == 2168) {
        try {
          P2168IngressSelection selected;
          selected.connection.disposition = LatestStartGameDisposition::Convert;
          selected.connection.protocol = record.protocol;
          selected.connection.sequence = record.sequence;
          selected.connection.peer = std::move(retained);
          selected.connection.connection_identity = record.identity;
          if (!FindP2168RegistrySendRecord(record.identity,
                                           selected.connection)) {
            lock.unlock();
            RejectLatestIngressSelection(captured);
            return DataStatus::BrokenData;
          }
          if (record.p2168_inventory.ready()) {
            selected.connection.item_binding = record.p2168_inventory.binding();
          }
          if (record.startGameForwarded && record.startGameRuntimeId != 0) {
            selected.player_runtime_id = record.startGameRuntimeId;
            selected.player_unique_id = record.startGamePlayerUniqueId;
          }
          selected.authenticated_player = record.authenticated_player;
          selected.simulation_thread = mLatestLevelThread;
          lock.unlock();
          return PrepareP2168IngressFrame(selected, frame);
        } catch (...) {
          // Capture failures still own the map lock; no record reference
          // survives the transition to unlocked conversion.
          if (lock.owns_lock()) lock.unlock();
          RejectLatestIngressSelection(captured);
          return DataStatus::BrokenData;
        }
      } else if (retained && retained.get() == peer &&
                 record.protocol == 1001 &&
                 mHookLifecycle.load(std::memory_order_acquire) ==
                     NativeHookLifecycle::Active &&
                 mLatestLoginReady.load(std::memory_order_acquire) && header &&
                 *header <= 0x3fffU) {
        if (record.loginState == LatestLoginState::Forwarded) {
          auto packetId = *header & 0x3ffU;
          packet_adapters::P1001TransactionResolvers transactionResolvers;
          if (packetId == 30 || packetId == 31 || packetId == 144) {
            transactionResolvers.item = resolveLatestStackRequestItem;
            transactionResolvers.block =
                [&](std::array<std::int32_t, 3> const& coordinates)
                -> std::optional<std::uint32_t> {
              // World reads stay on the observed simulation thread and in the
              // authenticated primary player's dimension. Never load a chunk
              // here.
              if (std::this_thread::get_id() != mLatestLevelThread ||
                  (*header >> 10) != 0 || !record.startGameForwarded ||
                  record.startGameRuntimeId == 0) {
                return std::nullopt;
              }
              auto session = mSessions.lookup(record.identity.ownerKey);
              if (!session || session->protocol != 1001 ||
                  session->state != SessionState::Authenticated ||
                  session->connectionToken != record.identity.connectionToken) {
                return std::nullopt;
              }
              auto level = ll::service::getLevel();
              if (!level) {
                return std::nullopt;
              }
              auto player = level->getRuntimePlayer(
                  ActorRuntimeID{record.startGameRuntimeId});
              if (!player) {
                return std::nullopt;
              }
              auto& source = player->getDimensionBlockSource();
              BlockPos position{coordinates[0], coordinates[1], coordinates[2]};
              if (!source.hasChunksAt(position, 0, true)) {
                return std::nullopt;
              }
              return static_cast<std::uint32_t>(
                  source.getBlock(position).mNetworkId);
            };
          }
          accepted = packetId != 1 && packetId != 193;
          if ((packetId == 147 || packetId == 30) &&
              record.inventoryObservations < 16) {
            ++record.inventoryObservations;
            inventoryObserved = true;
            inventoryPacketId = packetId;
          }
          // Observe only the complete primary-client End with no optional ID.
          // Unknown forms keep the existing native delivery path.
          if (*header ==
                  static_cast<std::uint32_t>(
                      MinecraftPacketIds::ServerboundLoadingScreenPacket) &&
              frame.size() - offset == 2 &&
              static_cast<unsigned char>(frame[offset]) ==
                  2U *
                      static_cast<unsigned>(ServerboundLoadingScreenPacketType::
                                                EndLoadingScreen) &&
              frame[offset + 1] == 0 && !record.loadingEndTick &&
              record.startGameForwarded && record.startGameRuntimeId != 0 &&
              !record.peer.owner_before(retained) &&
              !retained.owner_before(record.peer) &&
              mLatestStartGameReady.load(std::memory_order_acquire)) {
            auto session = mSessions.lookup(record.identity.ownerKey);
            if (session && session->protocol == 1001 &&
                session->state == SessionState::Authenticated &&
                session->connectionToken == record.identity.connectionToken) {
              record.loadingEndTick =
                  mLatestPositionTick.load(std::memory_order_relaxed);
            }
          }
          if (packetId == 8) {
            resourceResponse = true;
            std::string converted;
            accepted =
                mLatestStartGameReady.load(std::memory_order_acquire) &&
                packet_adapters::convertP1001ResourcePackResponseToP2225(
                    frame, converted) ==
                    packet_adapters::ResourcePackConversionStatus::Converted;
            if (accepted) {
              frame.swap(converted);
            }
          } else if (packetId == 129 || packetId == 135 || packetId == 175) {
            std::string converted;
            if (mLatestStartGameReady.load(std::memory_order_acquire)) {
              chunkStatus = packet_adapters::convertP1001ChunkControlToP2225(
                  frame, converted);
            }
            accepted = chunkStatus ==
                       packet_adapters::P2225ChunkConversionStatus::Converted;
            if (accepted) {
              frame.swap(converted);
            } else {
              chunkRejected = true;
              chunkPacketId = packetId;
            }
          } else if (packetId == 19) {
            std::string converted;
            if (mLatestStartGameReady.load(std::memory_order_acquire)) {
              positionStatus =
                  packet_adapters::convertP1001MovePlayerFrameToP2225(
                      frame, converted);
            }
            accepted =
                positionStatus ==
                packet_adapters::PlayerMovementConversionStatus::Converted;
            if (accepted) {
              frame.swap(converted);
            } else {
              positionRejected = true;
            }
          } else if (packetId == 44) {
            std::string converted;
            auto status = packet_adapters::convertP1001AnimateFrameToP2225(
                frame, converted);
            accepted =
                mLatestStartGameReady.load(std::memory_order_acquire) &&
                status == packet_adapters::AnimateConversionStatus::Converted;
            if (accepted) {
              frame.swap(converted);
            } else {
              getSelf().getLogger().warn(
                  "MagicStar latest_animate stage=ingress_rejected status={} "
                  "bytes={}",
                  static_cast<int>(status), originalSize);
            }
          } else if (packetId == 141) {
            std::string converted;
            auto status = packet_adapters::convertP1001AnvilDamageFrameToP2225(
                frame, converted);
            accepted =
                mLatestStartGameReady.load(std::memory_order_acquire) &&
                status ==
                    packet_adapters::AnvilDamageConversionStatus::Converted;
            if (accepted) {
              frame.swap(converted);
            } else {
              getSelf().getLogger().warn(
                  "MagicStar latest_anvil stage=ingress_rejected status={} "
                  "bytes={}",
                  static_cast<int>(status), originalSize);
            }
          } else if (packetId == 30 || packetId == 31) {
            std::string converted;
            packet_adapters::P1001ActorInteraction interaction;
            if (mLatestStartGameReady.load(std::memory_order_acquire)) {
              transactionStatus =
                  packetId == 30
                      ? packet_adapters::
                            convertP1001InventoryTransactionFrameToP2225(
                                frame, converted, transactionResolvers,
                                &interaction)
                      : packet_adapters::convertP1001MobEquipmentFrameToP2225(
                            frame, converted, transactionResolvers);
            }
            accepted =
                transactionStatus ==
                packet_adapters::P2225InventoryConversionStatus::Converted;
            if (accepted) {
              frame.swap(converted);
              // Queue only scalar identity; native actor reads belong to the
              // attack event.
              if (interaction.runtimeId != 0 && interaction.action == 1 &&
                  record.attackObservations < 16 && (*header >> 10) == 0 &&
                  record.startGameForwarded && record.startGameRuntimeId != 0 &&
                  mLatestMovementProbeEnabled.load(std::memory_order_acquire)) {
                record.attackRuntimeId = interaction.runtimeId;
                record.attackInputTick =
                    mLatestPositionTick.load(std::memory_order_relaxed);
                ++record.attackObservations;
                getSelf().getLogger().info(
                    "MagicStar p1001 attack_probe status=input_observed "
                    "connection={} target={} tick={}",
                    record.sequence, interaction.runtimeId,
                    record.attackInputTick);
              }
            } else {
              inventoryObserved = true;
              inventoryPacketId = packetId;
            }
          } else if (packetId == 147) {
            std::string converted;
            if (mLatestStartGameReady.load(std::memory_order_acquire)) {
              inventoryStatus =
                  packet_adapters::convertP1001ItemStackRequestFrameToP2225(
                      frame, converted, &inventoryCounts,
                      resolveLatestStackRequestItem);
            }
            accepted =
                inventoryStatus ==
                packet_adapters::ItemStackRequestConversionStatus::Converted;
            if (accepted) {
              frame.swap(converted);
            } else {
              inventoryObserved = true;
              inventoryPacketId = packetId;
            }
          } else if (packetId == 144) {
            std::string converted;
            if (mLatestStartGameReady.load(std::memory_order_acquire)) {
              movementStatus =
                  packet_adapters::convertP1001PlayerAuthInputToP2225(
                      frame, converted, transactionResolvers);
            }
            accepted =
                movementStatus ==
                packet_adapters::PlayerAuthInputConversionStatus::Converted;
            if (accepted) {
              frame.swap(converted);
              firstMovement = !record.movementFrameObserved;
              record.movementFrameObserved = true;
              movementConverted = true;
            } else {
              movementRejected = true;
            }
          }
        }
      }
      if (!accepted) {
        lock.unlock();
        RejectLatestIngressSelection(captured);
      }
    }
    if (movementConverted) {
      noteLatestMovementInput(peer, sequence);
    }
    if (inventoryObserved) {
      getSelf().getLogger().info(
          "MagicStar latest_inventory_request stage=ingress sequence={} "
          "packet_id={} disposition={} status={} bytes={} target_bytes={} "
          "requests={} actions={} first_action={} unsupported_action={}",
          sequence, inventoryPacketId, accepted ? "converted" : "rejected",
          inventoryPacketId == 30 || inventoryPacketId == 31
              ? static_cast<int>(transactionStatus)
              : static_cast<int>(inventoryStatus),
          originalSize, frame.size(), inventoryCounts.requests,
          inventoryCounts.actions, inventoryCounts.firstAction,
          inventoryCounts.unsupportedAction);
    }
    if (positionRejected) {
      getSelf().getLogger().warn(
          "MagicStar latest_move_player stage=format_rejected phase=c2s "
          "status={} bytes={}",
          static_cast<int>(positionStatus), originalSize);
    }
    if (chunkRejected) {
      getSelf().getLogger().warn(
          "MagicStar latest_chunks stage=control_rejected packet_id={} "
          "status={} bytes={}",
          chunkPacketId, static_cast<int>(chunkStatus), originalSize);
    }
    if (firstMovement) {
      getSelf().getLogger().info(
          "MagicStar latest_player_input stage=format_converted sequence={} "
          "count=1 bytes={} target_bytes={}",
          sequence, originalSize, frame.size());
    } else if (movementRejected) {
      getSelf().getLogger().warn(
          "MagicStar latest_player_input stage=format_rejected sequence={} "
          "status={} bytes={}",
          sequence, static_cast<int>(movementStatus), originalSize);
    }
    if (resourceResponse) {
      getSelf().getLogger().info(
          "MagicStar latest_resource_packs stage=response packet_id=8 bytes={} "
          "target_bytes={} status={}",
          originalSize, frame.size(), accepted ? "converted" : "rejected");
    }
    if (!accepted) {
      getSelf().getLogger().warn(
          "MagicStar latest_login stage=frame_rejected sequence={} protocol={}",
          sequence, captured.protocol);
    }
    return accepted ? DataStatus::HasData : DataStatus::BrokenData;
  } catch (...) {
    RejectLatestIngressSelection(captured);
    return DataStatus::BrokenData;
  }
}

bool MagicStar::processLatestLogin(
    NetworkIdentifier const& source, std::shared_ptr<LoginPacket> const& packet,
    LatestConnectionSelection& captured) noexcept {
  captured = {};
  try {
    auto identity = sessionIdentity(source);
    {
      std::scoped_lock lock(mIngressMutex);
      IngressRecord const* match = nullptr;
      BatchedNetworkPeer const* raw = nullptr;
      for (auto const& [peer, record] : mIngressBindings) {
        if (record.identity.ownerKey != identity.ownerKey ||
            record.identity.connectionToken != identity.connectionToken) {
          continue;
        }
        if (match) {
          return false;
        }
        match = &record;
        raw = peer;
      }
      if (!match || !OwnsLatestIngress(match->protocol, match->loginState)) {
        return true;
      }
      auto retained = match->peer.lock();
      if (!retained || retained.get() != raw ||
          match->peer.owner_before(retained) ||
          retained.owner_before(match->peer)) {
        return false;
      }
      captured.protocol = match->protocol;
      captured.sequence = match->sequence;
      captured.peer = std::move(retained);
      captured.connection_identity = match->identity;
      captured.disposition = LatestStartGameDisposition::Reject;
    }
    if (!IsLatestLoginCurrent(captured, LatestLoginState::Prepared)) {
      RejectLatestIngressSelection(captured);
      return false;
    }
    std::shared_ptr<BatchedNetworkPeer> currentPeer;
    if (auto network = ll::service::getNetworkSystem()) {
      if (auto connection = network->getConnectionFromId(source)) {
        currentPeer = connection->mBatchedPeer.lock();
      }
    }
    bool accepted = false;
    {
      std::scoped_lock lock(mIngressMutex);
      auto entry = mIngressBindings.find(captured.peer.get());
      bool unique = true;
      for (auto const& [peer, record] : mIngressBindings) {
        if (peer != captured.peer.get() &&
            record.identity.ownerKey == identity.ownerKey &&
            record.identity.connectionToken == identity.connectionToken) {
          unique = false;
        }
      }
      if (entry != mIngressBindings.end() && unique &&
          MatchesLatestSelection(entry->first, entry->second, captured) &&
          currentPeer && currentPeer.get() == captured.peer.get() &&
          !captured.peer.owner_before(currentPeer) &&
          !currentPeer.owner_before(captured.peer) &&
          entry->second.loginState == LatestLoginState::Prepared &&
          mHookLifecycle.load(std::memory_order_acquire) ==
              NativeHookLifecycle::Active &&
          IsLatestLoginProtocolReady(captured.protocol) && packet &&
          (captured.protocol != 2193 || packet->mSenderSubId == SubClientId::PrimaryClient) &&
          packet->mClientNetworkVersion == kCanonicalProtocol &&
          mSessions.markLoginForwarded(
              identity.ownerKey, identity.connectionToken, captured.protocol)) {
        entry->second.loginState = LatestLoginState::Forwarded;
        captured.disposition = captured.protocol == 2193
                                   ? LatestStartGameDisposition::Joining
                                   : LatestStartGameDisposition::Convert;
        accepted = true;
      }
    }
    if (!accepted) {
      RejectLatestIngressSelection(captured);
    }
    getSelf().getLogger().info(
        "MagicStar latest_login stage={} sequence={} protocol={} "
        "native_protocol={}",
        accepted ? "native_forward" : "native_rejected", captured.sequence,
        captured.protocol, kCanonicalProtocol);
    return accepted;
  } catch (...) {
    RejectLatestIngressSelection(captured);
    return false;
  }
}
#endif

LL_TYPE_INSTANCE_HOOK(
    IngressReceiveHook,
    ll::memory::HookPriority::Normal,
    BatchedNetworkPeer,
    &BatchedNetworkPeer::$_receivePacket,
    NetworkPeer::DataStatus,
    std::string& outData,
    std::shared_ptr<std::chrono::steady_clock::time_point> const& timepointPtr
) {
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
  auto& plugin = MagicStar::getInstance();
  auto captured = plugin.CaptureLatestIngressSelection(this);
  using Status = NetworkPeer::DataStatus;
  // A rejected frame has already been consumed by the native peer. Keep
  // reading its batch without starving other peers on a long run of drops.
  for (unsigned consumed = 0; consumed < 16; ++consumed) {
    Status status;
    try {
      status = origin(outData, timepointPtr);
    } catch (...) {
      if (!captured.peer) throw;
      plugin.RejectLatestIngressSelection(captured);
      outData.clear();
      return Status::BrokenData;
    }
    if (status != Status::HasData) {
      if (status == Status::BrokenData && captured.protocol == 2168) {
        plugin.RejectLatestIngressSelection(captured);
      }
      return status;
    }
    plugin.observeIngress(this, outData, captured);
    status = plugin.prepareLatestIngressFrame(this, outData, captured);
    if (status == Status::HasData) return status;
    outData.clear();
    if (status == Status::BrokenData) return status;
    if (!plugin.IsLatestLoginCurrent(captured, LatestLoginState::Forwarded)) break;
  }
  return Status::NoData;
#else
    auto status = origin(outData, timepointPtr);
    if (status == NetworkPeer::DataStatus::HasData) {
        MagicStar::getInstance().observeIngress(this, outData);
    }
    return status;
#endif
}

LL_STATIC_HOOK(
    RequestNetworkSettingsHook,
    ll::memory::HookPriority::High,
    gRequestDispatcherTarget,
    void,
    IPacketHandlerDispatcher const* dispatcher,
    NetworkIdentifier const& source,
    NetEventCallback& callback,
    std::shared_ptr<Packet>& packet
) {
    if (!packet) {
        return;
    }
    if (packet->getId() != MinecraftPacketIds::RequestNetworkSettings) {
        origin(dispatcher, source, callback, packet);
        return;
    }
    auto& request = static_cast<RequestNetworkSettingsPacket&>(*packet);
    auto& plugin = MagicStar::getInstance();
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    LatestConnectionSelection captured;
    auto disposition = plugin.processRequest(source, request, captured);
#else
    auto disposition = plugin.processRequest(source, request);
#endif
    if (disposition == RequestDisposition::PassOriginal) {
        origin(dispatcher, source, callback, packet);
        return;
    }
    if (disposition == RequestDisposition::Drop) {
        return;
    }

    // The latest SDK exposes the dispatcher but cannot construct this packet's
    // native vtable. Reuse its payload for native rejection and restore it even
    // if dispatch throws; no packet escapes with a substituted protocol.
    auto const requestOwner = packet;
    struct RestoreClientVersion {
        RequestNetworkSettingsPacketPayload& payload;
        int original;
        ~RestoreClientVersion() { payload.mClientNetworkVersion = original; }
    } restore{request, request.mClientNetworkVersion};
    if (disposition == RequestDisposition::NativeVersionReject) {
        request.mClientNetworkVersion = kNativeRejectProtocol;
    }
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD || MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    if (disposition == RequestDisposition::ForwardCanonicalCanary) {
        request.mClientNetworkVersion = kCanonicalProtocol;
    }
#endif
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    if (captured.peer &&
        disposition == RequestDisposition::ForwardCanonicalCanary &&
        !plugin.IsLatestLoginCurrent(captured,
                                     LatestLoginState::AwaitingLogin)) {
      plugin.RejectLatestIngressSelection(captured);
      return;
    }
    try {
        origin(dispatcher, source, callback, packet);
    } catch (...) {
      if (!captured.peer) {
        throw;
      }
      plugin.RejectLatestIngressSelection(captured);
    }
#else
    origin(dispatcher, source, callback, packet);
#endif
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
LatestConnectionSelection MagicStar::SelectLatestConnection(
    NetworkIdentifier const& source) {
  LatestConnectionSelection selected;
  selected.connection_identity = sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  IngressRecord const* match = nullptr;
  BatchedNetworkPeer const* raw = nullptr;
  for (auto const& [peer, record] : mIngressBindings) {
    if (record.identity.ownerKey != selected.connection_identity.ownerKey ||
        record.identity.connectionToken !=
            selected.connection_identity.connectionToken) {
      continue;
    }
    // Detect identity collisions before protocol filtering, including native
    // bindings.
    if (match) {
      selected.disposition = LatestStartGameDisposition::Reject;
      return selected;
    }
    match = &record;
    raw = peer;
  }
  if (!match) {
    return selected;
  }
  selected.protocol = match->protocol;
  selected.sequence = match->sequence;
  if (match->protocol != 1001 && match->protocol != 2168 &&
      !(match->protocol == 2193 && match->loginState != LatestLoginState::None)) {
    return selected;
  }
  selected.disposition = LatestStartGameDisposition::Reject;
  selected.peer = match->peer.lock();
  if (!selected.peer || selected.peer.get() != raw ||
      match->peer.owner_before(selected.peer) ||
      selected.peer.owner_before(match->peer)) {
    return selected;
  }
  if (match->p2168_inventory.ready()) {
    selected.item_binding = match->p2168_inventory.binding();
    selected.recipe_catalog = match->recipe_catalog;
  }
  if (selected.protocol == 2193 && IsLatestLoginProtocolReady(2193) &&
      match->loginState == LatestLoginState::Forwarded &&
      mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active) {
    selected.disposition = LatestStartGameDisposition::Joining;
  } else if (IsLatestWorldProtocolReady(selected.protocol) &&
      match->loginState == LatestLoginState::Forwarded &&
      mHookLifecycle.load(std::memory_order_acquire) ==
          NativeHookLifecycle::Active) {
    selected.disposition = LatestStartGameDisposition::Convert;
  } else if (match->loginState == LatestLoginState::AwaitingLogin &&
             mHookLifecycle.load(std::memory_order_acquire) ==
                 NativeHookLifecycle::Active &&
             IsLatestLoginProtocolReady(selected.protocol)) {
    selected.disposition = LatestStartGameDisposition::Negotiating;
  }
  return selected;
}

bool MagicStar::IsLatestConnectionCurrent(NetworkIdentifier const& source, LatestConnectionSelection const& expected) {
    auto current = SelectLatestConnection(source);
    return current.disposition == expected.disposition && current.protocol == expected.protocol
        && current.sequence == expected.sequence
        && current.connection_identity.ownerKey == expected.connection_identity.ownerKey
        && current.connection_identity.connectionToken == expected.connection_identity.connectionToken
        && current.peer.get() == expected.peer.get() && !current.peer.owner_before(expected.peer)
        && !expected.peer.owner_before(current.peer);
}

bool MagicStar::MatchesLatestSelection(
    BatchedNetworkPeer const* peer, IngressRecord const& record, LatestConnectionSelection const& expected
) const {
    auto retained = record.peer.lock();
    return retained && expected.peer && retained.get() == peer && peer == expected.peer.get()
        && record.sequence == expected.sequence && record.protocol == expected.protocol
        && record.identity.ownerKey == expected.connection_identity.ownerKey
        && record.identity.connectionToken == expected.connection_identity.connectionToken
        && !record.peer.owner_before(expected.peer) && !expected.peer.owner_before(record.peer);
}

MagicStar::IngressRecord* MagicStar::FindP2168RegistrySendRecord(
    SessionIdentity const& identity,
    LatestConnectionSelection const& expected) {
  if (expected.disposition != LatestStartGameDisposition::Convert ||
      expected.protocol != 2168 ||
      identity.ownerKey != expected.connection_identity.ownerKey ||
      identity.connectionToken !=
          expected.connection_identity.connectionToken ||
      mHookLifecycle.load(std::memory_order_acquire) !=
          NativeHookLifecycle::Active ||
      !IsLatestWorldProtocolReady(2168)) {
    return nullptr;
  }
  IngressRecord* match = nullptr;
  BatchedNetworkPeer const* raw = nullptr;
  for (auto& [peer, record] : mIngressBindings) {
    if (record.identity.ownerKey != identity.ownerKey ||
        record.identity.connectionToken != identity.connectionToken) {
      continue;
    }
    // Include every protocol when rejecting collisions with the full connection
    // identity.
    if (match) {
      return nullptr;
    }
    match = &record;
    raw = peer;
  }
  if (!match || !MatchesLatestSelection(raw, *match, expected) ||
      match->loginState != LatestLoginState::Forwarded) {
    return nullptr;
  }
  return match;
}

bool MagicStar::BindLatestPlayerIdentity(
    LatestConnectionSelection const& selected,
    AuthenticatedPlayerIdentity const& player) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = selected.protocol == 2168
      ? FindP2168RegistrySendRecord(selected.connection_identity, selected)
      : FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
  if (!record || player.runtime_id == 0 ||
      (record->startGameForwarded &&
       record->startGameRuntimeId != player.runtime_id) ||
      (record->authenticated_player &&
       *record->authenticated_player != player)) {
    return false;
  }
  const auto session = mSessions.lookup(record->identity.ownerKey);
  if (!session || session->state != SessionState::Authenticated ||
      session->protocol != selected.protocol ||
      session->connectionToken != record->identity.connectionToken) {
    return false;
  }
  // PlayerConnect and StartGame may arrive in either order. Each independently
  // records the native runtime ID; neither may replace the other's identity.
  record->authenticated_player = player;
  return true;
}

bool MagicStar::IsP2168StartGamePlayerCurrent(
    NetworkIdentifier const& source, LatestConnectionSelection const& selected,
    std::uint64_t runtime_id, std::int64_t unique_id) {
  const auto identity = sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  const auto* record = FindP2168RegistrySendRecord(identity, selected);
  return record && runtime_id != 0 &&
         (!record->startGameForwarded ||
          (record->startGameRuntimeId == runtime_id &&
           record->startGamePlayerUniqueId == unique_id)) &&
         (!record->authenticated_player ||
          record->authenticated_player->runtime_id == runtime_id);
}

bool MagicStar::BeginP2168ItemRegistrySend(
    NetworkIdentifier const& source,
    LatestConnectionSelection const& expected) {
  const auto identity = sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  return record && record->p2168_inventory.beginRegistrySend();
}

bool MagicStar::IsP2168BootstrapAnnouncementCurrent(
    NetworkIdentifier const& source,
    LatestConnectionSelection const& expected) {
  const auto identity = sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  // Registration and registry publication share the same retained-generation
  // prerequisites; only the announcement additionally requires pre-StartGame.
  const auto* record = FindP2168RegistrySendRecord(identity, expected);
  return record && !record->startGameForwarded;
}

P2168InventoryDelivery MagicStar::RouteP2168EarlyInventory(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    packet_adapters::P2168InventoryStatus bootstrap_status,
    std::unique_ptr<packet_adapters::P1001BodyPacket>& packet,
    std::shared_ptr<const packet_adapters::P2168ItemBinding>& binding) {
  const auto identity = sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  return record ? record->p2168_inventory.route(bootstrap_status, packet, binding)
                : P2168InventoryDelivery::kRejected;
}

bool MagicStar::CommitP2168ItemRegistrySend(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    std::shared_ptr<const packet_adapters::P2168ItemBinding> const& binding,
    P2168InventoryBatch& pending) {
  if (!binding) return false;
  const auto identity = sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  return record && record->p2168_inventory.releaseBatchOrPublish(binding, pending);
}

bool MagicStar::BeginP2168RecipeSend(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected) {
  const auto identity = sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  if (!record || !record->p2168_inventory.ready() ||
      record->p2168_inventory.binding() != expected.item_binding ||
      record->recipe_catalog != expected.recipe_catalog ||
      record->recipe_send_pending) {
    return false;
  }
  // Keep catalogue updates and their references ordered without calling the
  // native sender under the ingress lock.
  record->recipe_send_pending = true;
  return true;
}

void MagicStar::FinishP2168RecipeSend(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    std::shared_ptr<const packet_adapters::P2168RecipeCatalog> next_catalog) {
  const auto identity = sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  if (!record || !record->recipe_send_pending ||
      record->recipe_catalog != expected.recipe_catalog) {
    return;
  }
  if (next_catalog) record->recipe_catalog = std::move(next_catalog);
  record->recipe_send_pending = false;
}

void MagicStar::MarkLatestClosing(IngressRecord& record,
                                  LatestConnectionSelection const& selected) {
  if (record.loginState == LatestLoginState::Closing) return;
  // Before admission, RequestNetworkSettings still owns the native version
  // rejection. Only schedule a disconnect once MagicStar has taken the route.
  if (record.protocol == 2168 && record.loginState != LatestLoginState::None) {
    const auto session = mSessions.lookup(record.identity.ownerKey);
    const auto route = session && session->protocol == 2168 &&
                               session->connectionToken == record.identity.connectionToken &&
                               session->state == SessionState::Authenticated
                           ? P2168DisconnectRoute::Player : P2168DisconnectRoute::Transport;
    mP2168Disconnects.push_back({selected, record.disconnect_source, route});
  }
  record.loginState = LatestLoginState::Closing;
  (void)mSessions.markClosing(record.identity.ownerKey, record.identity.connectionToken);
}

void MagicStar::DisconnectP2168Peer(P2168DisconnectRequest request) noexcept {
  // The level thread owns the native disconnect. A reconnect may have reused
  // the endpoint since reception. Both the generation and native peer must match.
  try {
    request.selection.disposition = LatestStartGameDisposition::Reject;
    if (!request.source || !IsLatestConnectionCurrent(*request.source, request.selection)) return;
    if (auto network = ll::service::getNetworkSystem()) {
      {
        std::scoped_lock lock(*network->mConnectionsMutex);
        auto connection = network->getConnectionFromId(*request.source);
        if (!connection) return;
        const auto peer = connection->mBatchedPeer.lock();
        const auto& expected = request.selection.peer;
        if (!peer || peer.get() != expected.get() ||
            peer.owner_before(expected) || expected.owner_before(peer)) return;
      }
      if (!IsLatestConnectionCurrent(*request.source, request.selection)) return;
      if (request.route == P2168DisconnectRoute::Player) {
        if (auto handler = ll::service::getServerNetworkHandler()) {
          handler->disconnectClient(*request.source, SubClientId::PrimaryClient,
                                    Connection::DisconnectFailReason::BadPacket);
          return;
        }
      }
      if (const auto& connector = network->mRemoteConnector) {
        connector->closeNetworkConnection(*request.source);
        return;
      }
    }
  } catch (...) {}
  // A transient service failure must not strand an admitted peer in Closing.
  try {
    std::scoped_lock lock(mIngressMutex);
    const auto entry = mIngressBindings.find(request.selection.peer.get());
    if (entry != mIngressBindings.end() &&
        MatchesLatestSelection(entry->first, entry->second, request.selection) &&
        entry->second.loginState == LatestLoginState::Closing) {
      mP2168Disconnects.push_back(std::move(request));
    }
  } catch (...) {}
}

void MagicStar::RejectLatestIngressSelection(
    LatestConnectionSelection const& expected) noexcept {
  try {
    std::scoped_lock lock(mIngressMutex);
    auto entry = mIngressBindings.find(expected.peer.get());
    if (entry == mIngressBindings.end() ||
        !MatchesLatestSelection(entry->first, entry->second, expected)) {
      return;
    }
    MarkLatestClosing(entry->second, expected);
  } catch (...) {}
}

void MagicStar::FinishP2193Close(LatestConnectionSelection const& expected) noexcept {
  try {
    std::scoped_lock lock(mIngressMutex);
    auto entry = mIngressBindings.find(expected.peer.get());
    if (entry == mIngressBindings.end() || expected.protocol != 2193 ||
        !MatchesLatestSelection(entry->first, entry->second, expected)) {
      return;
    }
    mIngressBindings.erase(entry);
    auto const& identity = expected.connection_identity;
    for (auto const& [peer, record] : mIngressBindings) {
      if (record.identity.ownerKey == identity.ownerKey &&
          record.identity.connectionToken == identity.connectionToken) {
        return;
      }
    }
    (void)mSessions.erase(identity.ownerKey, identity.connectionToken);
  } catch (...) {}
}

NetworkPeer::DataStatus MagicStar::PrepareP2168IngressFrame(
    P2168IngressSelection const& snapshot, std::string& frame) noexcept {
  const auto& selected = snapshot.connection;
  try {
    std::size_t offset = 0;
    const auto header =
        packet_adapters::wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU) {
      RejectLatestIngressSelection(selected);
      return NetworkPeer::DataStatus::BrokenData;
    }
    const auto packet_id = *header & 0x3ffU;
    packet_adapters::P2168ItemAccess access{
        selected.item_binding.get(), resolveLatestStackRequestItem,
        ResolveLatestNamedItem};
    packet_adapters::P2168TransactionResolvers transaction;
    transaction.item = access;
    transaction.block = [&](const std::array<std::int32_t, 3>& coordinates)
        -> std::optional<std::uint32_t> {
      // The snapshot retains no map references. World access stays on the
      // observed simulation thread and never loads a chunk for a client claim.
      if (std::this_thread::get_id() != snapshot.simulation_thread ||
          (*header >> 10) != 0 || !snapshot.player_runtime_id) {
        return std::nullopt;
      }
      {
        std::scoped_lock lock(mIngressMutex);
        auto* record = FindP2168RegistrySendRecord(
            selected.connection_identity, selected);
        if (!record || !record->startGameForwarded ||
            record->startGameRuntimeId != *snapshot.player_runtime_id ||
            mLatestLevelThread != snapshot.simulation_thread) {
          return std::nullopt;
        }
      }
      const auto session = mSessions.lookup(selected.connection_identity.ownerKey);
      if (!session || session->protocol != 2168 ||
          session->state != SessionState::Authenticated ||
          session->connectionToken != selected.connection_identity.connectionToken) {
        return std::nullopt;
      }
      auto level = ll::service::getLevel();
      if (!level) return std::nullopt;
      auto player = level->getRuntimePlayer(
          ActorRuntimeID{*snapshot.player_runtime_id});
      if (!player) return std::nullopt;
      auto& source = player->getDimensionBlockSource();
      BlockPos position{coordinates[0], coordinates[1], coordinates[2]};
      if (!source.hasChunksAt(position, 0, true)) return std::nullopt;
      return static_cast<std::uint32_t>(source.getBlock(position).mNetworkId);
    };

    std::string converted;
    bool accepted = false;
    switch (packet_id) {
      case 18:   // MoveActorAbsolute
      case 19:   // MovePlayer
      case 32:   // MobArmorEquipment
      case 39:   // SetActorData
      case 40:   // SetActorMotion
      case 41:   // SetActorLink
      case 326:  // PlayerLocation
        // BDS owns these state updates. Client movement uses PlayerAuthInput.
        break;
      case 56:
      case 74:
      case 93: {
        if ((*header >> 10) != 0 || !snapshot.player_runtime_id ||
            !snapshot.authenticated_player ||
            snapshot.authenticated_player->runtime_id !=
                *snapshot.player_runtime_id) {
          break;
        }
        const auto body = std::string_view(frame).substr(offset);
        if (packet_id == 74) {
          if (!snapshot.player_unique_id ||
              !packet_adapters::ConvertP2168BossEventToP2225(
                  body, *snapshot.player_unique_id, converted)) {
            break;
          }
          converted.insert(0, frame, 0, offset);
        } else if (packet_id == 93) {
          std::string native_body;
          if (packet_adapters::ConvertP2168PlayerSkinToP2225(body, native_body) !=
                  packet_adapters::P2168PlayerSkinStatus::kConverted ||
              packet_adapters::detail::p2225RosterPackUuid(body.substr(0, 16)) !=
                  snapshot.authenticated_player->uuid) {
            break;
          }
          converted.assign(frame, 0, offset);
          converted.append(native_body);
        } else {
          if (!packet_adapters::ValidateP2168BlockActorData(body)) break;
          converted = frame;
        }
        std::scoped_lock lock(mIngressMutex);
        const auto* record = FindP2168RegistrySendRecord(
            selected.connection_identity, selected);
        if (!record || !record->startGameForwarded ||
            record->startGameRuntimeId != *snapshot.player_runtime_id ||
            record->authenticated_player != snapshot.authenticated_player ||
            (packet_id == 74 && record->startGamePlayerUniqueId !=
                                    snapshot.player_unique_id)) {
          break;
        }
        const auto session = mSessions.lookup(record->identity.ownerKey);
        if (session && session->state == SessionState::Authenticated &&
            session->protocol == 2168 &&
            session->connectionToken == record->identity.connectionToken) {
          // Native handlers retain content, editing and boss membership authority.
          frame.swap(converted);
          return NetworkPeer::DataStatus::HasData;
        }
        break;
      }
      case 9:
      case 34:
      case 35:
      case 36:
      case 48:
      case 60:
      case 62:
      case 64:
      case 68:
      case 75:
      case 77:
      case 78:
      case 90:
      case 97:
      case 98:
      case 101:
      case 102:
      case 105:
      case 109:
      case 123:
      case 125:
      case 131:
      case 132:
      case 138:
      case 139:
      case 140:
      case 141:
      case 152:
      case 154:
      case 171:
      case 178:
      case 184:
      case 185:
      case 306:
      case 315:
      case 322:
      case 329:
      case 332:
      case 343: {
        if ((*header >> 10) != 0 || !snapshot.player_runtime_id) break;
        const auto body = std::string_view(frame).substr(offset);
        if (packet_id == 315) {
          if (!packet_adapters::ConvertP2168DiagnosticsToP2225(body, converted)) {
            break;
          }
          converted.insert(0, frame, 0, offset);
        } else if (!(packet_id == 9
                         ? packet_adapters::ValidateP2168PlayerChat(body)
                         : packet_adapters::ValidateP2168PlayerRequest(
                               packet_id, body, *snapshot.player_runtime_id))) {
          break;
        }
        std::unique_lock lock(mIngressMutex);
        auto* record = FindP2168RegistrySendRecord(
            selected.connection_identity, selected);
        if (!record || !record->startGameForwarded ||
            record->startGameRuntimeId != *snapshot.player_runtime_id) {
          break;
        }
        // Native handlers retain chat, command, inventory and player authority.
        const auto session = mSessions.lookup(record->identity.ownerKey);
        if (session && session->state == SessionState::Authenticated &&
            session->protocol == 2168 &&
            session->connectionToken == record->identity.connectionToken) {
          if (packet_id == 315) frame.swap(converted);
          if (packet_id == 322 && !record->prediction_observed) {
            record->prediction_observed = true;
            lock.unlock();
            getSelf().getLogger().info("MagicStar p2168_gameplay stage=prediction_forwarded sequence={} bytes={}",
                                       selected.sequence, frame.size());
          }
          return NetworkPeer::DataStatus::HasData;
        }
        break;
      }
      case 33:
      case 321: {
        packet_adapters::BootstrapControlFrame control;
        accepted = (*header >> 10) == 0 &&
                   packet_adapters::InspectBootstrapControlFrame(frame, control) ==
                       packet_adapters::BootstrapControlStatus::kValidated;
        if (accepted) converted = frame;
        break;
      }
      case 4:
      case 45:
      case 69:
      case 113:
      case 115:
      case 312: {
        packet_adapters::BootstrapControlFrame control;
        accepted = packet_adapters::InspectBootstrapControlFrame(frame, control) ==
                   packet_adapters::BootstrapControlStatus::kValidated;
        // Native handlers retain player, loading-screen and container authority.
        if (accepted) converted = frame;
        break;
      }
      case 47:
        accepted = packet_adapters::ValidateP2168ContainerClose(
            std::string_view(frame).substr(offset));
        if (accepted) converted = frame;
        break;
      case 307:
        accepted = (*header >> 10) == 0 && snapshot.player_runtime_id &&
                   packet_adapters::ValidateP2168InventoryOptions(
                       std::string_view(frame).substr(offset));
        if (accepted) converted = frame;
        break;
      case 8:
        accepted = packet_adapters::ConvertP2168ResourcePackResponseFrameToP2225(
                       frame, converted) ==
                   packet_adapters::ResourcePackConversionStatus::Converted;
        break;
      case 84:
        accepted = packet_adapters::ConvertP2168ResourcePackChunkRequestFrameToP2225(
                       frame, converted) ==
                   packet_adapters::ResourcePackConversionStatus::Converted;
        break;
      case 323:
      case 340: {
        const auto body = std::string_view(frame).substr(offset);
        // These controls can arrive before StartGame. BDS owns pack exchange order.
        accepted = *header == packet_id &&
                   (packet_id == 323
                        ? packet_adapters::ValidateP2168ClientOptions(body)
                        : body.empty());
        if (accepted) converted = frame;
        break;
      }
      case 94:   // SubClientLogin
        // A split-screen login has its own identity and needs a separate route.
        return NetworkPeer::DataStatus::NoData;
      case 156:  // PacketViolationWarning
      case 305:  // RefreshEntitlements
        // Neither notification has a dedicated-server handler override.
        return NetworkPeer::DataStatus::NoData;
      case 5:
      case 92:
      case 155:
      case 342:
      case 350: {
        const auto body = std::string_view(frame).substr(offset);
        if (*header != packet_id ||
            !packet_adapters::ValidateP2168PlayerServiceRequest(packet_id, body)) {
          return NetworkPeer::DataStatus::NoData;
        }
        std::scoped_lock lock(mIngressMutex);
        const auto* record = FindP2168RegistrySendRecord(
            selected.connection_identity, selected);
        if (!record) return NetworkPeer::DataStatus::NoData;
        const auto session = mSessions.lookup(record->identity.ownerKey);
        if (!session || session->protocol != 2168 ||
            session->connectionToken != record->identity.connectionToken) {
          return NetworkPeer::DataStatus::NoData;
        }
        // Disconnect belongs to the connection, even before a player is bound.
        if (packet_id == 5 && session->state == SessionState::LoginForwarded) {
          return NetworkPeer::DataStatus::HasData;
        }
        if (session->state == SessionState::Authenticated &&
            (packet_id == 5 || record->authenticated_player)) {
          return NetworkPeer::DataStatus::HasData;
        }
        return NetworkPeer::DataStatus::NoData;
      }
      case 129:
      case 135:
      case 175:
        accepted = packet_adapters::ConvertP2168ChunkControlToP2225(
                       frame, converted) ==
                   packet_adapters::P2225ChunkConversionStatus::Converted;
        break;
      case 30:
        accepted = selected.item_binding &&
                   packet_adapters::ConvertP2168InventoryTransactionFrameToP2225(
                       frame, converted, transaction) ==
                       packet_adapters::P2168TransactionStatus::Converted;
        break;
      case 31:
        accepted = selected.item_binding &&
                   packet_adapters::P2168MobEquipmentFrameToP2225(
                       frame, converted, access) ==
                       packet_adapters::P2168InventoryStatus::Converted;
        break;
      case 44:
        accepted = packet_adapters::ConvertP2168AnimateFrameToP2225(
                       frame, converted) ==
                   packet_adapters::AnimateConversionStatus::Converted;
        break;
      case 144: {
        packet_adapters::P2168PlayerAuthInputResolvers resolvers{transaction,
                                                               access};
        accepted = selected.item_binding &&
                   packet_adapters::ConvertP2168PlayerAuthInputFrameToP2225(
                       frame, converted, resolvers) ==
                       packet_adapters::P2168PlayerAuthInputStatus::Converted;
        break;
      }
      case 147:
        accepted = selected.item_binding &&
                   packet_adapters::ConvertP2168ItemStackRequestFrameToP2225(
                       frame, converted, access) ==
                       packet_adapters::P2168StackRequestStatus::Converted;
        break;
      default:
        break;
    }
    if (accepted) {
      std::scoped_lock lock(mIngressMutex);
      auto* record = FindP2168RegistrySendRecord(
          selected.connection_identity, selected);
      accepted = record &&
                 (!selected.item_binding ||
                  (record->p2168_inventory.ready() &&
                   record->p2168_inventory.binding() == selected.item_binding));
      if (accepted) frame.swap(converted);
    }
    if (accepted) return NetworkPeer::DataStatus::HasData;
    // A rejected request has made no native state change. Once the primary
    // player has entered the world, only a failed session handshake is fatal.
    if (packet_id != 1 && packet_id != 4 && packet_id != 193 && snapshot.player_runtime_id) {
      std::unique_lock lock(mIngressMutex);
      auto* record = FindP2168RegistrySendRecord(selected.connection_identity, selected);
      if (!record) return NetworkPeer::DataStatus::NoData;
      const auto session = mSessions.lookup(record->identity.ownerKey);
      if (record->startGameForwarded && record->startGameRuntimeId == *snapshot.player_runtime_id &&
          session && session->state == SessionState::Authenticated && session->protocol == 2168 &&
          session->connectionToken == record->identity.connectionToken) {
        if (record->discarded_frame_observations < 8) {
          ++record->discarded_frame_observations;
          lock.unlock();
          getSelf().getLogger().warn("MagicStar p2168_gameplay stage=frame_discarded sequence={} packet_id={} bytes={}",
                                     selected.sequence, packet_id, frame.size());
        }
        return NetworkPeer::DataStatus::NoData;
      }
    }
    getSelf().getLogger().warn("MagicStar p2168_join stage=ingress_rejected sequence={} packet_id={} bytes={}",
                               selected.sequence, packet_id, frame.size());
    RejectLatestIngressSelection(selected);
    return NetworkPeer::DataStatus::BrokenData;
  } catch (...) {
    RejectLatestIngressSelection(selected);
    return NetworkPeer::DataStatus::BrokenData;
  }
}

void MagicStar::ObserveP2168Telemetry(LatestConnectionSelection const& selected,
                                      packet_adapters::P2168TelemetryStatus status) noexcept {
  try {
    const unsigned outcome = 1U << static_cast<unsigned>(status);
    {
      std::scoped_lock lock(mIngressMutex);
      auto* record = FindP2168RegistrySendRecord(selected.connection_identity, selected);
      if (!record || (record->telemetry_outcomes_observed & outcome) != 0) return;
      record->telemetry_outcomes_observed |= outcome;
    }
    getSelf().getLogger().info("MagicStar p2168_gameplay stage=telemetry sequence={} packet_id=65 status={}",
                               selected.sequence, static_cast<int>(status));
  } catch (...) {}
}

void MagicStar::ObserveP2168FilteredLevelEvent(
    LatestConnectionSelection const& selected, packet_adapters::P2168LevelEventStatus status,
    std::string_view body) noexcept {
  try {
    {
      std::scoped_lock lock(mIngressMutex);
      auto* record = FindP2168RegistrySendRecord(selected.connection_identity, selected);
      if (!record || record->filtered_level_event_observations >= 8) return;
      ++record->filtered_level_event_observations;
    }
    packet_adapters::detail::PacketCursor cursor(body);
    const auto event_id = cursor.signed32();
    cursor.skip(12);
    const auto event_data = cursor.signed32();
    getSelf().getLogger().info(
        "MagicStar p2168_gameplay stage=level_event_filtered sequence={} event_id={} event_data={} status={}",
        selected.sequence, event_id, event_data, static_cast<int>(status));
  } catch (...) {}
}

void MagicStar::MarkP2168SpawnForwarded(LatestConnectionSelection const& selected) noexcept {
  try {
    std::scoped_lock lock(mIngressMutex);
    if (auto* record = FindP2168RegistrySendRecord(selected.connection_identity, selected)) {
      record->spawnForwarded = true;
    }
  } catch (...) {}
}

bool MagicStar::SkipP2168UnadaptedEgress(
    LatestConnectionSelection const& selected, MinecraftPacketIds id) {
  {
    std::scoped_lock lock(mIngressMutex);
    auto* record = FindP2168RegistrySendRecord(selected.connection_identity, selected);
    if (!record || !record->startGameForwarded || !record->spawnForwarded ||
        !record->p2168_inventory.ready() || !record->authenticated_player ||
        record->authenticated_player->runtime_id != record->startGameRuntimeId) return false;
    const auto session = mSessions.lookup(record->identity.ownerKey);
    if (!session || session->state != SessionState::Authenticated ||
        session->protocol != 2168 || session->connectionToken != record->identity.connectionToken) return false;
    if (record->unadapted_egress_observations >= 8) return true;
    ++record->unadapted_egress_observations;
  }
  try {
    getSelf().getLogger().info("MagicStar p2168_gameplay stage=unadapted_egress_skipped sequence={} packet_id={}",
                              selected.sequence, static_cast<int>(id));
  } catch (...) {}
  return true;
}

void MagicStar::observeLatestJoinSend(NetworkIdentifier const& source,
                                      LatestConnectionSelection const& selected,
                                      MinecraftPacketIds id) noexcept {
  try {
    if (selected.disposition != LatestStartGameDisposition::Convert ||
        !IsLatestConnectionCurrent(source, selected)) {
      return;
    }
    auto identity = sessionIdentity(source);
    std::uint64_t sequence;
    unsigned ordinal;
    {
      std::scoped_lock lock(mIngressMutex);
      auto entry = mIngressBindings.find(selected.peer.get());
      if (entry == mIngressBindings.end()) {
        return;
      }
      auto& record = entry->second;
      if (!MatchesLatestSelection(entry->first, record, selected) ||
          record.loginState != LatestLoginState::Forwarded ||
          record.identity.ownerKey != identity.ownerKey ||
          record.identity.connectionToken != identity.connectionToken ||
          mHookLifecycle.load(std::memory_order_acquire) !=
              NativeHookLifecycle::Active ||
          !IsLatestWorldProtocolReady(record.protocol) ||
          record.joinSendObservations >= 64) {
        return;
      }
      sequence = record.sequence;
      ordinal = ++record.joinSendObservations;
    }
    // Observe send entry only: an adapter or the native send can still reject
    // this packet.
    getSelf().getLogger().info(
        "MagicStar latest_join stage=send_enter sequence={} ordinal={} "
        "packet_id={}",
        sequence, ordinal, static_cast<int>(id));
  } catch (...) {
  }
}

void MagicStar::observeLatestBlockDefinitions(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    StartGamePacket const& packet) noexcept {
  if (!expected.peer) {
    return;
  }
  try {
    auto identity = sessionIdentity(source);
    std::uint64_t sequence;
    {
      std::scoped_lock lock(mIngressMutex);
      auto entry = mIngressBindings.find(expected.peer.get());
      if (entry == mIngressBindings.end()) {
        return;
      }
      auto& record = entry->second;
      if (!MatchesLatestSelection(entry->first, record, expected) ||
          record.loginState != LatestLoginState::Forwarded ||
          record.identity.ownerKey != identity.ownerKey ||
          record.identity.connectionToken != identity.connectionToken ||
          mHookLifecycle.load(std::memory_order_acquire) !=
              NativeHookLifecycle::Active ||
          !IsLatestWorldProtocolReady(record.protocol) ||
          record.blockDefinitionsObserved) {
        return;
      }
      record.blockDefinitionsObserved = true;
      sequence = record.sequence;
    }
    // Names and root keys distinguish advertised definitions without retaining
    // tag values.
    constexpr std::size_t maxEntries = 128;
    constexpr std::size_t maxBytes = 16U * 1024U;
    auto safeToken = [](std::string_view token) {
      return !token.empty() && token.size() <= 256 &&
             std::all_of(token.begin(), token.end(), [](unsigned char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                      (c >= '0' && c <= '9') || c == '_' || c == ':' ||
                      c == '.' || c == '/' || c == '-';
             });
    };
    std::string entries;
    std::size_t observed = 0;
    auto const& definitions = packet.mBlockProperties.get();
    for (auto const& definition : definitions) {
      if (observed == maxEntries) {
        break;
      }
      std::string_view name = definition.mName.get();
      auto const& tags = definition.mTag->mTags;
      if (!safeToken(name) || tags.size() > 128) {
        break;
      }
      std::vector<std::string_view> keys;
      for (auto const& tag : tags) {
        if (!safeToken(tag.first)) {
          break;
        }
        keys.emplace_back(tag.first);
      }
      if (keys.size() != tags.size()) {
        break;
      }
      std::sort(keys.begin(), keys.end());
      std::size_t entryBytes = name.size() + 3;
      for (auto key : keys) {
        entryBytes += key.size() + 1;
      }
      if (entryBytes > maxBytes - entries.size()) {
        break;
      }
      std::string entry(name);
      entry.push_back('[');
      for (auto key : keys) {
        entry.append(key);
        entry.push_back(',');
      }
      entry.append("];");
      if (entry.size() > maxBytes - entries.size()) {
        break;
      }
      entries.append(entry);
      ++observed;
    }
    getSelf().getLogger().info(
        "MagicStar latest_block_definitions sequence={} total={} observed={} "
        "truncated={} entries={}",
        sequence, definitions.size(), observed, observed != definitions.size(),
        entries);
  } catch (...) {
  }
}

void MagicStar::rejectLatestStartGame(
    NetworkIdentifier const& source, SubClientId recipientSubId, LatestConnectionSelection const& expected
) noexcept {
    if (!expected.peer) { return; }
    try {
        auto identity = sessionIdentity(source);
        if (expected.protocol == 2168) {
            if (identity.ownerKey == expected.connection_identity.ownerKey &&
                identity.connectionToken == expected.connection_identity.connectionToken) {
                RejectLatestIngressSelection(expected);
            }
            return;
        }
        bool matched = false;
        {
            std::scoped_lock lock(mIngressMutex);
            for (auto& [peer, record] : mIngressBindings) {
                if (MatchesLatestSelection(peer, record, expected)
                    && record.identity.ownerKey == identity.ownerKey && record.identity.connectionToken == identity.connectionToken
                    && record.loginState != LatestLoginState::Closing) {
                    record.loginState = LatestLoginState::Closing;
                    matched = true;
                }
            }
            if (matched) { (void)mSessions.markClosing(identity.ownerKey, identity.connectionToken); }
        }
        // A close during serialization can remove the original route. Never
        // disconnect a later connection merely because its identifier matches.
        auto closing = expected;
        closing.disposition = LatestStartGameDisposition::Reject;
        if (matched && IsLatestConnectionCurrent(source, closing)) {
            if (auto handler = ll::service::getServerNetworkHandler()) {
                handler->disconnectClient(source, recipientSubId,
                    expected.protocol == 2193 ? Connection::DisconnectFailReason::VersionMismatch
                                              : Connection::DisconnectFailReason::BadPacket);
            }
        }
    } catch (...) {}
}

void MagicStar::markLatestStartGameForwarded(
    NetworkIdentifier const& source, LatestConnectionSelection const& expected,
    std::uint64_t runtimeId, SubClientId recipientSubId,
    std::optional<std::int64_t> uniqueId) noexcept {
  if (!expected.peer || runtimeId == 0 ||
      recipientSubId != SubClientId::PrimaryClient) {
    return;
  }
  try {
    auto identity = sessionIdentity(source);
    std::scoped_lock lock(mIngressMutex);
    for (auto& [peer, record] : mIngressBindings) {
      if (!MatchesLatestSelection(peer, record, expected) ||
          record.loginState != LatestLoginState::Forwarded ||
          record.identity.ownerKey != identity.ownerKey ||
          record.identity.connectionToken != identity.connectionToken) {
        continue;
      }
      auto retained = record.peer.lock();
      if (!retained || retained.get() != peer) {
        return;
      }
      if (mHookLifecycle.load(std::memory_order_acquire) !=
              NativeHookLifecycle::Active ||
          !IsLatestWorldProtocolReady(record.protocol)) {
        return;
      }
      if (record.protocol == 2168 &&
          (!uniqueId ||
           (record.startGameForwarded &&
            (record.startGameRuntimeId != runtimeId ||
             record.startGamePlayerUniqueId != uniqueId)) ||
           (record.authenticated_player &&
            record.authenticated_player->runtime_id != runtimeId))) {
        MarkLatestClosing(record, expected);
        return;
      }
      record.startGameForwarded = true;
      if (record.startGameRuntimeId == 0) {
        record.startGameRuntimeId = runtimeId;
        record.startGamePlayerUniqueId = uniqueId;
      }
      return;
    }
  } catch (...) {
  }
}

void MagicStar::noteLatestMovementInput(BatchedNetworkPeer const* peer, std::uint64_t sequence) noexcept {
    if (!mLatestMovementProbeEnabled.load(std::memory_order_acquire)) { return; }
    try {
        SessionIdentity identity;
        {
            std::scoped_lock lock(mIngressMutex);
            auto entry = mIngressBindings.find(peer);
            if (entry == mIngressBindings.end()) { return; }
            auto const& record = entry->second;
            auto retained = record.peer.lock();
            if (!retained || retained.get() != peer || record.sequence != sequence || record.protocol != 1001
                || record.loginState != LatestLoginState::Forwarded || !record.startGameForwarded
                || record.peer.owner_before(retained) || retained.owner_before(record.peer)) { return; }
            identity = record.identity;
        }
        auto session = mSessions.lookup(identity.ownerKey);
        if (!session || session->protocol != 1001 || session->connectionToken != identity.connectionToken
            || session->state != SessionState::Authenticated) { return; }
        auto tick = mLatestPositionTick.load(std::memory_order_relaxed);
        if (!mLatestMovementProbe.noteInput(identity.ownerKey, identity.connectionToken, tick)) { return; }

        bool routeCurrent = false;
        {
            std::scoped_lock lock(mIngressMutex);
            auto entry = mIngressBindings.find(peer);
            if (entry != mIngressBindings.end()) {
                auto const& record = entry->second;
                auto retained = record.peer.lock();
                routeCurrent = retained && retained.get() == peer && record.sequence == sequence
                    && record.protocol == 1001 && record.loginState == LatestLoginState::Forwarded
                    && record.startGameForwarded && record.identity.ownerKey == identity.ownerKey
                    && record.identity.connectionToken == identity.connectionToken
                    && !record.peer.owner_before(retained) && !retained.owner_before(record.peer);
            }
        }
        auto currentSession = mSessions.lookup(identity.ownerKey);
        if (!routeCurrent || !currentSession || currentSession->protocol != 1001
            || currentSession->connectionToken != identity.connectionToken
            || currentSession->state != SessionState::Authenticated) {
            mLatestMovementProbe.erase(identity.ownerKey, identity.connectionToken);
        }
    } catch (...) {
        mLatestMovementProbeEnabled.store(false, std::memory_order_release);
        mLatestMovementProbe.clear();
        getSelf().getLogger().warn("MagicStar p1001 movement_probe status=unavailable");
    }
}

void MagicStar::observeLatestAttack(ll::event::PlayerAttackEvent& event) noexcept {
    if (!mLatestMovementProbeEnabled.load(std::memory_order_acquire)) { return; }
    try {
        auto& player = event.self();
        auto& target = event.target();
        if (player.getClientSubId() != SubClientId::PrimaryClient || !target.isInWorld() || !target.hasUniqueID()
            || player.getDimensionId() != target.getDimensionId()) { return; }
        auto identity = sessionIdentity(player.getNetworkIdentifier());
        auto session = mSessions.lookup(identity.ownerKey);
        if (!session || session->protocol != 1001 || session->state != SessionState::Authenticated
            || session->connectionToken != identity.connectionToken) { return; }
        auto playerRuntime = player.getRuntimeID().rawID;
        auto targetRuntime = target.getRuntimeID().rawID;
        auto tick = mLatestPositionTick.load(std::memory_order_relaxed);
        std::scoped_lock lock(mIngressMutex);
        for (auto& [peer, record] : mIngressBindings) {
            auto retained = record.peer.lock();
            if (!retained || retained.get() != peer || record.protocol != 1001
                || record.loginState != LatestLoginState::Forwarded || !record.startGameForwarded
                || record.startGameRuntimeId != playerRuntime || record.identity.ownerKey != identity.ownerKey
                || record.identity.connectionToken != identity.connectionToken
                || record.attackRuntimeId != targetRuntime || tick < record.attackInputTick
                || tick - record.attackInputTick > 4 || record.attackHealth
                || record.peer.owner_before(retained) || retained.owner_before(record.peer)) { continue; }
            // LL publishes this event before Player::attack; observe, never cancel or change it.
            record.attackHealth = IngressRecord::AttackHealth{targetRuntime, target.getOrCreateUniqueID().rawID, tick, target.getHealth()};
            record.attackRuntimeId = 0;
            return;
        }
    } catch (...) {}
}

void MagicStar::sampleLatestPositions(Level& level, std::uint64_t tick) noexcept {
    try {
        auto ready = [&] {
            return mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active
                && mLatestLoginReady.load(std::memory_order_acquire)
                && mLatestStartGameReady.load(std::memory_order_acquire);
        };
        if (!ready()) { return; }
        auto pending = mLatestMovementProbeEnabled.load(std::memory_order_acquire)
            ? mLatestMovementProbe.pending(tick) : std::vector<MovementPositionProbe::Pending>{};
        level.forEachPlayer([&](Player& player) {
            if (player.getClientSubId() != SubClientId::PrimaryClient) { return true; }
            auto identity = sessionIdentity(player.getNetworkIdentifier());
            bool hasPending = false;
            for (auto const& sample : pending) {
                if (sample.ownerKey == identity.ownerKey && sample.connectionToken == identity.connectionToken) {
                    hasPending = true;
                    break;
                }
            }
            auto authenticated = [&] {
                auto session = mSessions.lookup(identity.ownerKey);
                return session && session->protocol == 1001 && session->connectionToken == identity.connectionToken
                    && session->state == SessionState::Authenticated;
            };
            if (!ready() || !authenticated()) { return true; }
            std::shared_ptr<BatchedNetworkPeer> selected;
            std::uint64_t sequence = 0;
            std::uint64_t runtimeId = 0;
            std::optional<std::uint64_t> loadingEndTick;
            bool initialPending = false;
            std::optional<IngressRecord::AttackHealth> attackHealth;
            {
                std::scoped_lock lock(mIngressMutex);
                for (auto const& [peer, record] : mIngressBindings) {
                    if (record.protocol != 1001 || record.loginState != LatestLoginState::Forwarded
                        || !record.startGameForwarded || record.startGameRuntimeId == 0
                        || record.identity.ownerKey != identity.ownerKey
                        || record.identity.connectionToken != identity.connectionToken) { continue; }
                    auto retained = record.peer.lock();
                    if (retained && retained.get() == peer && !record.peer.owner_before(retained)
                        && !retained.owner_before(record.peer)) {
                        if (selected) { return true; }
                        selected = std::move(retained);
                        sequence = record.sequence;
                        runtimeId = record.startGameRuntimeId;
                        loadingEndTick = record.loadingEndTick;
                        initialPending = !record.initialPositionReported && loadingEndTick
                            && tick >= *loadingEndTick && tick - *loadingEndTick >= 2;
                        if (mLatestMovementProbeEnabled.load(std::memory_order_acquire) && record.attackHealth
                            && tick > record.attackHealth->tick) { attackHealth = record.attackHealth; }
                    }
                }
            }
            if (!selected || (!initialPending && !hasPending && !attackHealth)
                || player.getRuntimeID().rawID != runtimeId) { return true; }

            std::optional<int> targetHealth;
            if (attackHealth && tick - attackHealth->tick <= 4) {
                auto target = level.getRuntimeEntity(ActorRuntimeID{attackHealth->runtimeId}, false);
                if (target && target->isInWorld() && target->hasUniqueID()
                    && target->getOrCreateUniqueID().rawID == attackHealth->uniqueId
                    && target->getDimensionId() == player.getDimensionId()) { targetHealth = target->getHealth(); }
            }

            auto position = player.getPosition();
            if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)
                || std::abs(position.x) > 30000000 || std::abs(position.y) > 30000000
                || std::abs(position.z) > 30000000) { return true; }
            auto sectionY = std::floor(static_cast<double>(position.y) / 16.0);
            if (sectionY < -127.0 || sectionY > 126.0) { return true; }
            auto currentIdentity = sessionIdentity(player.getNetworkIdentifier());
            if (player.getClientSubId() != SubClientId::PrimaryClient || player.getRuntimeID().rawID != runtimeId
                || currentIdentity.ownerKey != identity.ownerKey
                || currentIdentity.connectionToken != identity.connectionToken) { return true; }
            // Commit only against the same live ingress generation after native actor reads.
            std::scoped_lock lock(mIngressMutex);
            auto entry = mIngressBindings.find(selected.get());
            if (entry == mIngressBindings.end() || !ready() || !authenticated()) { return true; }
            auto& record = entry->second;
            auto retained = record.peer.lock();
            if (!retained || retained.get() != selected.get() || record.sequence != sequence
                || record.peer.owner_before(selected) || selected.owner_before(record.peer)
                || record.protocol != 1001 || record.loginState != LatestLoginState::Forwarded
                || !record.startGameForwarded || record.startGameRuntimeId != runtimeId
                || record.identity.ownerKey != identity.ownerKey
                || record.identity.connectionToken != identity.connectionToken) { return true; }
            if (initialPending && !record.initialPositionReported && record.loadingEndTick == loadingEndTick) {
                record.initialPositionReported = true;
                getSelf().getLogger().info(
                    "MagicStar p1001 initial_position status=position_sample connection={} tick={} x={} y={} z={}",
                    sequence, tick, position.x, position.y, position.z);
            }
            if (!mLatestMovementProbeEnabled.load(std::memory_order_acquire)) { return true; }
            if (attackHealth && record.attackHealth && record.attackHealth->tick == attackHealth->tick
                && record.attackHealth->runtimeId == attackHealth->runtimeId) {
                record.attackHealth.reset();
                if (targetHealth) {
                    getSelf().getLogger().info(
                        "MagicStar p1001 attack_probe status=health_sample connection={} sample={} tick={} before={} after={}",
                        sequence, record.attackObservations, tick, attackHealth->health, *targetHealth);
                }
            }
            for (auto const& sample : pending) {
                if (sample.ownerKey != identity.ownerKey || sample.connectionToken != identity.connectionToken) { continue; }
                if (mLatestMovementProbe.commit(sample, tick)) {
                    getSelf().getLogger().info(
                        "MagicStar p1001 movement_probe status=position_sample connection={} sample={} inputs={} tick={} x={} y={} z={}",
                        sequence, sample.sequence, sample.inputs, tick, position.x, position.y, position.z
                    );
                }
            }
            return true;
        });
    } catch (...) {
        mLatestMovementProbeEnabled.store(false, std::memory_order_release);
        mLatestMovementProbe.clear();
        getSelf().getLogger().warn("MagicStar p1001 movement_probe status=unavailable");
    }
}

bool MagicStar::ValidateP2168BootstrapAbi() {
  using ResourceStatus = packet_adapters::ResourcePackConversionStatus;
  const char* phase = "source_registry";
  auto rejected = [&] {
    getSelf().getLogger().warn(
        "MagicStar p2168_bootstrap stage=native_contracts_rejected phase={}",
        phase);
    return false;
  };
  try {
    if (!validateLatestBlockRegistryAbi()) return rejected();
    auto level = ll::service::getLevel();
    if (!level) return rejected();
    const auto directory = getSelf().getDataDir() / "p2168-bootstrap-abi";
    std::filesystem::create_directories(directory);
    auto export_body = [&](std::string_view name, std::string_view body) {
      std::ofstream file(directory / std::string(name), std::ios::binary);
      file.write(body.data(), static_cast<std::streamsize>(body.size()));
      file.close();
      return static_cast<bool>(file);
    };
    auto native_roundtrip = [](MinecraftPacketIds id, std::string_view body) {
      auto decoded = MinecraftPackets::createPacket(id);
      if (!decoded || decoded->getId() != id) return false;
      ReadOnlyBinaryStream input(body, false);
      if (!decoded->_read(input) || input.mHasOverflowed ||
          input.mReadPointer != body.size()) {
        return false;
      }
      BinaryStream encoded;
      decoded->write(encoded);
      return encoded.mBuffer == body;
    };
    phase = "resource_output";
    for (auto id : {MinecraftPacketIds::ResourcePacksInfo,
                    MinecraftPacketIds::ResourcePackStack,
                    MinecraftPacketIds::ResourcePackDataInfo,
                    MinecraftPacketIds::ResourcePackChunkData}) {
      auto native = MinecraftPackets::createPacket(id);
      if (!native || native->getId() != id) return rejected();
      BinaryStream source;
      native->write(source);
      if (!native_roundtrip(id, source.mBuffer)) return rejected();
      std::string target;
      ResourceStatus status;
      switch (id) {
        case MinecraftPacketIds::ResourcePacksInfo:
          status = packet_adapters::ConvertP2225ResourcePacksInfoToP2168(
              source.mBuffer, target);
          break;
        case MinecraftPacketIds::ResourcePackStack:
          status = packet_adapters::ConvertP2225ResourcePackStackToP2168(
              source.mBuffer, target);
          break;
        case MinecraftPacketIds::ResourcePackDataInfo:
          status = packet_adapters::ConvertP2225ResourcePackDataInfoToP2168(
              source.mBuffer, target);
          break;
        case MinecraftPacketIds::ResourcePackChunkData:
          status = packet_adapters::ConvertP2225ResourcePackChunkDataToP2168(
              source.mBuffer, target);
          break;
        default:
          return rejected();
      }
      if (status != ResourceStatus::Converted || target != source.mBuffer ||
          !export_body(std::to_string(static_cast<int>(id)) + ".target.bin",
                       target)) {
        return rejected();
      }
    }
    phase = "resource_input";
    for (auto id : {MinecraftPacketIds::ResourcePackClientResponse,
                    MinecraftPacketIds::ResourcePackChunkRequest}) {
      auto native = MinecraftPackets::createPacket(id);
      if (!native || native->getId() != id) return rejected();
      BinaryStream source;
      native->write(source);
      // Both primary-client headers fit one canonical byte.
      std::string frame(1, static_cast<char>(id));
      frame += source.mBuffer;
      std::string target;
      auto status =
          id == MinecraftPacketIds::ResourcePackClientResponse
              ? packet_adapters::ConvertP2168ResourcePackResponseFrameToP2225(
                    frame, target)
              : packet_adapters::
                    ConvertP2168ResourcePackChunkRequestFrameToP2225(frame,
                                                                     target);
      if (status != ResourceStatus::Converted || target != frame ||
          !native_roundtrip(id, std::string_view(target).substr(1)) ||
          !export_body(std::to_string(static_cast<int>(id)) + ".native.bin",
                       source.mBuffer)) {
        return rejected();
      }
    }
    phase = "world_version";
    auto world_version =
        level->getLevelData().getBaseGameVersion().mSemVersion->asString();
    getSelf().getLogger().info(
        "MagicStar p2168_bootstrap stage=world_version version={}", world_version);
    if (world_version != "*") {
      return rejected();
    }
    phase = "start_game_factory";
    auto native = MinecraftPackets::createPacket(MinecraftPacketIds::StartGame);
    if (!native || native->getId() != MinecraftPacketIds::StartGame) {
      return rejected();
    }
    auto& start_game = static_cast<StartGamePacket&>(*native);
    // Factory defaults contain an invalid version. Seed this fixture with the
    // ANY policy already established for the actual vanilla world above.
    auto& fixture_version = start_game.mSettings->mBaseGameVersion.get();
    fixture_version.mSemVersion->mValidVersion = true;
    fixture_version.mSemVersion->mAnyVersion = true;
    fixture_version.mNeverCompatible = false;
    start_game.mBlockNetworkIdsAreHashes = true;
    start_game.mServerEnabledClientSideGeneration = true;
    start_game.mRuntimeId->rawID = 42;
    // Synthetic metadata distinguishes source observation from the rewritten
    // target checksum; actual registry identity was checked above.
    start_game.mServerBlockTypeRegistryChecksum = 0x0123456789abcdefULL;
    BinaryStream source;
    native->write(source);
    phase = "start_game_roundtrip";
    if (!export_body("11.native.bin", source.mBuffer)) return rejected();
    if (!native_roundtrip(MinecraftPacketIds::StartGame, source.mBuffer)) {
      return rejected();
    }
    phase = "vanilla_conversion";
    std::string target;
    packet_adapters::P2225StartGameSourceMetadata metadata;
    if (packet_adapters::ConvertP2225StartGameToP2168Vanilla(
            source.mBuffer, target, metadata, Sha256Lowercase) !=
            packet_adapters::StartGameConversionStatus::Converted ||
        metadata.checksum != static_cast<std::uint64_t>(
                                 start_game.mServerBlockTypeRegistryChecksum) ||
        metadata.block_properties != start_game.mBlockProperties.get().size() ||
        metadata.base_game_version != "*" || !metadata.hashes ||
        !metadata.client_generation) {
      return rejected();
    }
    phase = "wrapper";
    packet_adapters::P1001BodyPacket wrapped(*native, target);
    BinaryStream encoded;
    wrapped.write(encoded);
    if (encoded.mBuffer != target || wrapped.getId() != native->getId() ||
        wrapped.getName() != native->getName() ||
        wrapped.mPriority != native->mPriority ||
        wrapped.mReliability != native->mReliability ||
        wrapped.mSenderSubId != native->mSenderSubId ||
        wrapped.mHandler != native->mHandler ||
        wrapped.mIsHandled != native->mIsHandled ||
        wrapped.mReceiveTimepoint != native->mReceiveTimepoint ||
        wrapped.mCompressible != native->mCompressible) {
      return rejected();
    }
    phase = "synthetic_export";
    if (!export_body("11.native.bin", source.mBuffer) ||
        !export_body("11.target.bin", target)) {
      return rejected();
    }
    getSelf().getLogger().info(
        "MagicStar p2168_bootstrap stage=native_contracts_verified "
        "resource_outputs=4 resource_inputs=2 start_game_bytes={} "
        "target_bytes={}",
        source.mBuffer.size(), target.size());
    return true;
  } catch (...) {
    return rejected();
  }
}

bool MagicStar::validateLatestResourcePacksAbi() {
    try {
        auto info = MinecraftPackets::createPacket(MinecraftPacketIds::ResourcePacksInfo);
        auto stack = MinecraftPackets::createPacket(MinecraftPacketIds::ResourcePackStack);
        auto response = MinecraftPackets::createPacket(MinecraftPacketIds::ResourcePackClientResponse);
        if (!info || info->getId() != MinecraftPacketIds::ResourcePacksInfo
            || !stack || stack->getId() != MinecraftPacketIds::ResourcePackStack
            || !response || response->getId() != MinecraftPacketIds::ResourcePackClientResponse) { return false; }
        BinaryStream infoBytes;
        info->write(infoBytes);
        std::string legacyInfo;
        if (packet_adapters::convertP2225ResourcePacksInfoToP1001(infoBytes.mBuffer, legacyInfo)
            != packet_adapters::ResourcePackConversionStatus::Converted) { return false; }
        packet_adapters::detail::ResourcePackCursor cursor(infoBytes.mBuffer);
        cursor.skip(20);
        cursor.string();
        auto countOffset = cursor.offset();
        auto count = cursor.var32();
        auto countWidth = cursor.offset() - countOffset;
        if (!cursor.valid() || legacyInfo.size() + countWidth != infoBytes.mBuffer.size() + 2
            || (count == 0 && legacyInfo.size() != infoBytes.mBuffer.size() + 1)) { return false; }
        BinaryStream stackBytes;
        stack->write(stackBytes);
        if (!packet_adapters::validateP2225ResourcePackStack(stackBytes.mBuffer)) { return false; }
        BinaryStream responseBytes;
        response->write(responseBytes);
        auto index = packet_adapters::validateP2225ResourcePackResponse(responseBytes.mBuffer);
        if (!index || static_cast<ResourcePackClientResponsePacket const&>(*response).mResponse.get().index() != *index) {
            return false;
        }
        auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::ResourcePackClientResponse);
        if (!decoded || decoded->getId() != MinecraftPacketIds::ResourcePackClientResponse) { return false; }
        ReadOnlyBinaryStream input(std::string_view(responseBytes.mBuffer), false);
        if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != responseBytes.mBuffer.size()
            || static_cast<ResourcePackClientResponsePacket const&>(*decoded).mResponse.get().index() != *index) { return false; }
        BinaryStream roundtrip;
        decoded->write(roundtrip);
        if (roundtrip.mBuffer != responseBytes.mBuffer) { return false; }
        getSelf().getLogger().info("MagicStar latest_resource_packs stage=native_resource_packs_verified packet_id=6 bytes={} target_bytes={} stack_bytes={} response_bytes={} default_index={}",
            infoBytes.mBuffer.size(), legacyInfo.size(), stackBytes.mBuffer.size(), responseBytes.mBuffer.size(), *index);
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar latest_resource_packs stage=native_resource_packs_rejected");
    return false;
}

bool MagicStar::validateLatestPlayerAuthInputAbi() {
    static_assert(static_cast<int>(PlayerAuthInputPacketPayload::InputData::InputNum) == 66);
    static_assert(static_cast<int>(NewInteractionModel::Count) == 3);
    try {
        auto canonical = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerAuthInputPacket);
        if (!canonical || canonical->getId() != MinecraftPacketIds::PlayerAuthInputPacket) { return false; }
        BinaryStream body;
        canonical->write(body);
        auto layout = packet_adapters::validateP2225OrdinaryPlayerAuthInputBody(body.mBuffer);
        if (!layout) {
            auto const& payload = static_cast<PlayerAuthInputPacket const&>(*canonical);
            getSelf().getLogger().warn(
                "MagicStar latest_player_input stage=native_format_rejected bytes={} serialization_mode={} input_mode={} play_mode={} interaction_model={}",
                body.mBuffer.size(), static_cast<int>(canonical->getSerializationMode()),
                static_cast<int>(payload.mInputMode), static_cast<int>(payload.mPlayMode),
                static_cast<int>(payload.mNewInteractionModel)
            );
            return false;
        }
        auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerAuthInputPacket);
        if (!decoded || decoded->getId() != MinecraftPacketIds::PlayerAuthInputPacket) { return false; }
        ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
        if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != body.mBuffer.size()) {
            getSelf().getLogger().warn("MagicStar latest_player_input stage=native_read_rejected bytes={} consumed={} overflow={}",
                body.mBuffer.size(), input.mReadPointer, input.mHasOverflowed);
            return false;
        }
        auto const& originalFlags = static_cast<PlayerAuthInputPacket const&>(*canonical).mInputData.get().mContainer;
        auto const& decodedFlags = static_cast<PlayerAuthInputPacket const&>(*decoded).mInputData.get().mContainer;
        if (layout->interactionModel != static_cast<std::uint32_t>(static_cast<PlayerAuthInputPacket const&>(*canonical).mNewInteractionModel)
            || layout->interactionModel != static_cast<std::uint32_t>(static_cast<PlayerAuthInputPacket const&>(*decoded).mNewInteractionModel)) {
            getSelf().getLogger().warn("MagicStar latest_player_input stage=native_model_rejected");
            return false;
        }
        for (std::size_t index = 0; index < layout->flags.size(); ++index) {
            if (originalFlags.test(index) != layout->flags[index]
                || decodedFlags.test(index) != layout->flags[index]) {
                getSelf().getLogger().warn("MagicStar latest_player_input stage=native_flags_rejected");
                return false;
            }
        }
        BinaryStream roundtrip;
        decoded->write(roundtrip);
        if (roundtrip.mBuffer != body.mBuffer) {
            getSelf().getLogger().warn("MagicStar latest_player_input stage=native_roundtrip_rejected");
            return false;
        }
        std::string blockFrame;
        packet_adapters::wire::appendVarUInt32(blockFrame, 144);
        blockFrame.append(32, char{0});
        auto flags = std::uint64_t{1} << 35;
        do {
            auto octet = static_cast<std::uint8_t>(flags & 127);
            flags >>= 7;
            blockFrame.push_back(static_cast<char>(octet | (flags ? 128 : 0)));
        } while (flags);
        blockFrame.append({1, 0, 1});
        blockFrame.append(8, char{0});
        blockFrame.push_back(1);
        blockFrame.append(12, char{0});
        packet_adapters::wire::appendVarUInt32(blockFrame, 10);
        for (auto action : {0U, 2U, 36U, 52U, 54U}) {
            for (auto field : {action, 2U, 128U, 4U, 2U}) {
                packet_adapters::wire::appendVarUInt32(blockFrame, field);
            }
        }
        blockFrame.append(28, char{0});
        std::string blockTarget;
        if (packet_adapters::convertP1001PlayerAuthInputToP2225(blockFrame, blockTarget)
            != packet_adapters::PlayerAuthInputConversionStatus::Converted) { return false; }
        std::size_t blockHeader = 0;
        if (packet_adapters::wire::readVarUInt<std::uint32_t>(blockTarget, blockHeader) != 144) { return false; }
        auto blockNative = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerAuthInputPacket);
        if (!blockNative) { return false; }
        ReadOnlyBinaryStream blockInput(std::string_view(blockTarget).substr(blockHeader), false);
        if (!blockNative->_read(blockInput) || blockInput.mHasOverflowed
            || blockInput.mReadPointer != blockTarget.size() - blockHeader) { return false; }
        BinaryStream blockWritten;
        blockNative->write(blockWritten);
        if (blockWritten.mBuffer != std::string_view(blockTarget).substr(blockHeader)) { return false; }
        getSelf().getLogger().info("MagicStar latest_player_input stage=native_block_actions_verified actions=5");
        getSelf().getLogger().info("MagicStar latest_player_input stage=native_factory_verified bytes={} flags_count={} interaction_model={}",
            body.mBuffer.size(), layout->flagsCount, layout->interactionModel);
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar latest_player_input stage=native_factory_rejected");
    return false;
}

bool MagicStar::validateLatestChunkAbi() {
    auto& logger = getSelf().getLogger();
    for (auto id : {MinecraftPacketIds::FullChunkData, MinecraftPacketIds::SubChunkPacket,
                    MinecraftPacketIds::SubChunkRequestPacket, MinecraftPacketIds::ClientCacheStatus}) {
        std::size_t bodySize = 0;
        std::size_t targetSize = 0;
        auto status = packet_adapters::P2225ChunkConversionStatus::Malformed;
        auto rejected = [&](char const* phase) {
            logger.warn("MagicStar latest_chunks stage=native_factory_rejected packet_id={} phase={} status={} bytes={} target_bytes={}",
                static_cast<int>(id), phase, static_cast<int>(status), bodySize, targetSize);
            return false;
        };
        try {
            auto native = MinecraftPackets::createPacket(id);
            if (!native || native->getId() != id) { return rejected("factory"); }
            BinaryStream body;
            native->write(body);
            bodySize = body.mBuffer.size();
            auto decoded = MinecraftPackets::createPacket(id);
            if (!decoded || decoded->getId() != id) { return rejected("read_factory"); }
            ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != bodySize) { return rejected("read"); }
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            if (roundtrip.mBuffer != body.mBuffer) { return rejected("roundtrip"); }
            std::string target;
            if (id == MinecraftPacketIds::FullChunkData) {
                status = packet_adapters::convertP2225LevelChunkToP1001(body.mBuffer, target);
            } else if (id == MinecraftPacketIds::SubChunkPacket) {
                status = packet_adapters::convertP2225SubChunkToP1001(body.mBuffer, target);
            } else {
                if (id == MinecraftPacketIds::ClientCacheStatus
                    && (bodySize != 1 || static_cast<unsigned char>(body.mBuffer[0]) > 1
                        || (body.mBuffer[0] != 0) != static_cast<bool>(static_cast<ClientCacheStatusPacket const&>(*native).mEnabled))) {
                    return rejected("cache_framing");
                }
                std::string frame;
                packet_adapters::wire::appendVarUInt32(frame, static_cast<std::uint32_t>(id));
                auto headerSize = frame.size();
                frame.append(body.mBuffer);
                status = packet_adapters::convertP1001ChunkControlToP2225(frame, target);
                if (status != packet_adapters::P2225ChunkConversionStatus::Converted) { return rejected("control"); }
                if (id == MinecraftPacketIds::SubChunkRequestPacket) {
                    if (target != frame) { return rejected("request_bytes"); }
                } else {
                    if (target.size() != headerSize + 1 || target.back() != 0) { return rejected("cache_false"); }
                    ReadOnlyBinaryStream uncached(std::string_view(target).substr(headerSize), false);
                    if (!decoded->_read(uncached) || uncached.mHasOverflowed || uncached.mReadPointer != 1
                        || static_cast<ClientCacheStatusPacket const&>(*decoded).mEnabled) { return rejected("cache_read"); }
                    BinaryStream falseRoundtrip;
                    decoded->write(falseRoundtrip);
                    if (falseRoundtrip.mBuffer != std::string(1, '\0')) { return rejected("cache_write"); }
                }
                target.erase(0, headerSize);
            }
            targetSize = target.size();
            if (status != packet_adapters::P2225ChunkConversionStatus::Converted) { return rejected("conversion"); }
            logger.info("MagicStar latest_chunks stage=native_factory_verified packet_id={} bytes={} target_bytes={}",
                static_cast<int>(id), bodySize, targetSize);
        } catch (...) { return rejected("exception"); }
    }
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::SubChunkPacket);
        if (!native) { return false; }
        auto& subchunk = static_cast<SubChunkPacket&>(*native);
        subchunk.mCacheEnabled = false;
        subchunk.mCenterPos = SubChunkPos{0, 4, 0};
        auto const& rows = packet_adapters::detail::kP2225BlockProjectionRows;
        auto changed = std::find_if(rows.begin(), rows.end(), [](auto const& row) {
            return row.target <= 0xffffffffULL && row.target != row.source;
        });
        if (changed == rows.end()) { return false; }
        std::string storage{"\x09\x01\x04\x01", 4};
        packet_adapters::wire::appendVarUInt32(storage, (changed->source << 1) ^ (0U - (changed->source >> 31)));
        SubChunkPacketPayload::SubChunkPacketData entry;
        entry.mResult = SubChunkPacketPayload::SubChunkRequestResult::Success;
        entry.mSerializedSubChunk = storage;
        entry.mBlobId.get().reset();
        subchunk.mSubChunkData.get().push_back(entry);
        BinaryStream body;
        native->write(body);
        auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::SubChunkPacket);
        if (!decoded) { return false; }
        ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
        if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != body.mBuffer.size()) { return false; }
        BinaryStream roundtrip;
        decoded->write(roundtrip);
        if (roundtrip.mBuffer != body.mBuffer) { return false; }
        std::string target;
        if (packet_adapters::convertP2225SubChunkToP1001(body.mBuffer, target)
                != packet_adapters::P2225ChunkConversionStatus::Converted) { return false; }
        packet_adapters::detail::P2225ChunkCursor cursor(target);
        (void)cursor.byte();
        for (unsigned field = 0; field < 4; ++field) { (void)cursor.signed32(); }
        (void)cursor.take(8);
        auto view = packet_adapters::NetworkSubChunkView::readPrefix(cursor.slice());
        if (!cursor.valid() || !view || view->blockNetworkId(0, 0) != changed->target) { return false; }
        logger.info("MagicStar latest_block_projection stage=native_subchunk_verified bytes={} target_bytes={}",
            body.mBuffer.size(), target.size());
    } catch (...) { return false; }
    try {
        auto rejected = [&](char const* phase) {
            logger.warn("MagicStar latest_chunks stage=native_optional_data_rejected phase={}", phase);
            return false;
        };
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::SubChunkPacket);
        if (!native) { return rejected("factory"); }
        auto& subchunk = static_cast<SubChunkPacket&>(*native);
        subchunk.mCacheEnabled = false;
        subchunk.mDimensionType = DimensionType{0};
        subchunk.mCenterPos = SubChunkPos{0, 4, 0};
        // Empty optional data is valid for failure and all-air results, while a
        // successful storage response must still contain a readable V9 prefix.
        std::string expected{"\0\0\0\x08\0\x05\0\0\0", 9};
        for (unsigned result = 2; result <= 6; ++result) {
            SubChunkPacketPayload::SubChunkPacketData entry;
            entry.mResult = static_cast<SubChunkPacketPayload::SubChunkRequestResult>(result);
            auto y = static_cast<schar>(static_cast<int>(result) - 4);
            entry.mSubChunkPosOffset->mY = y;
            entry.mBlobId.get().reset();
            subchunk.mSubChunkData.get().push_back(entry);
            expected.append({'\0', static_cast<char>(y), '\0', static_cast<char>(result), '\0', '\0', '\0'});
        }
        BinaryStream body;
        native->write(body);
        auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::SubChunkPacket);
        if (!decoded) { return rejected("read_factory"); }
        ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
        if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != body.mBuffer.size()) { return rejected("read"); }
        BinaryStream roundtrip;
        decoded->write(roundtrip);
        if (roundtrip.mBuffer != body.mBuffer) { return rejected("roundtrip"); }
        std::string target;
        std::uint32_t reasons = 0;
        auto conversion = packet_adapters::convertP2225SubChunkToP1001(body.mBuffer, target, &reasons);
        if (conversion != packet_adapters::P2225ChunkConversionStatus::Converted || reasons != 0 || target != expected) {
            auto mismatch = std::mismatch(target.begin(), target.end(), expected.begin(), expected.end());
            logger.warn("MagicStar latest_chunks stage=native_optional_data_mismatch status={} reasons={} bytes={} target_bytes={} expected_bytes={} prefix_bytes={}",
                static_cast<int>(conversion), reasons, body.mBuffer.size(), target.size(), expected.size(),
                static_cast<std::size_t>(mismatch.first - target.begin()));
            return rejected("conversion");
        }
        for (std::size_t end = 0; end < body.mBuffer.size(); ++end) {
            if (packet_adapters::convertP2225SubChunkToP1001(std::string_view(body.mBuffer).substr(0, end), target)
                    == packet_adapters::P2225ChunkConversionStatus::Converted || target != expected) { return rejected("truncation"); }
        }
        subchunk.mSubChunkData.get().front().mResult = SubChunkPacketPayload::SubChunkRequestResult::Success;
        BinaryStream missingStorage;
        native->write(missingStorage);
        if (packet_adapters::convertP2225SubChunkToP1001(missingStorage.mBuffer, target, &reasons)
                != packet_adapters::P2225ChunkConversionStatus::Unsupported || reasons != 4 || target != expected) { return rejected("missing_storage"); }
        logger.info("MagicStar latest_chunks stage=native_optional_data_verified entries=5 bytes={} target_bytes={}",
            body.mBuffer.size(), expected.size());
    } catch (...) { return false; }
    for (auto id : {MinecraftPacketIds::UpdateBlock, MinecraftPacketIds::UpdateBlockSynced,
                    MinecraftPacketIds::UpdateSubChunkBlocks}) {
        try {
            auto native = MinecraftPackets::createPacket(id);
            if (!native || native->getId() != id) { return false; }
            auto const& rows = packet_adapters::detail::kP2225BlockProjectionRows;
            auto changed = std::find_if(rows.begin(), rows.end(), [](auto const& row) {
                return row.target <= 0xffffffffULL && row.target != row.source;
            });
            if (changed == rows.end()) { return false; }
            if (id == MinecraftPacketIds::UpdateBlock) {
                static_cast<UpdateBlockPacket&>(*native).mRuntimeId = changed->source;
            } else if (id == MinecraftPacketIds::UpdateBlockSynced) {
                static_cast<UpdateBlockSyncedPacket&>(*native).mRuntimeId = changed->source;
            } else {
                UpdateSubChunkNetworkBlockInfo entry{};
                entry.mRuntimeId = changed->source;
                static_cast<UpdateSubChunkBlocksPacket&>(*native).mBlocksChanged->mStandards.get().push_back(entry);
            }
            BinaryStream body;
            native->write(body);
            auto decoded = MinecraftPackets::createPacket(id);
            if (!decoded) { return false; }
            ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != body.mBuffer.size()) { return false; }
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            if (roundtrip.mBuffer != body.mBuffer) { return false; }
            std::string target;
            if (packet_adapters::convertP2225BlockUpdateToP1001(static_cast<std::uint32_t>(id), body.mBuffer, target)
                != packet_adapters::P2225ChunkConversionStatus::Converted) { return false; }
            packet_adapters::detail::P2225ChunkCursor cursor(target);
            for (unsigned axis = 0; axis < 3; ++axis) { (void)cursor.signed32(); }
            if (id == MinecraftPacketIds::UpdateSubChunkBlocks) {
                if (cursor.var32() != 1) { return false; }
                for (unsigned axis = 0; axis < 3; ++axis) { (void)cursor.signed32(); }
            }
            if (cursor.var32() != changed->target || !cursor.valid()) { return false; }
            logger.info("MagicStar latest_block_projection stage=native_update_verified packet_id={} bytes={} target_bytes={}",
                static_cast<int>(id), body.mBuffer.size(), target.size());
        } catch (...) { return false; }
    }
    return true;
}

bool MagicStar::validateLatestInventoryAbi() {
    auto& logger = getSelf().getLogger();
    try {
        static_assert(static_cast<int>(MinecraftPacketIds::ItemStackRequest) == 147);
        auto hex = [](std::string_view digits) {
            std::string bytes;
            auto nibble = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
            for (std::size_t index = 0; index < digits.size(); index += 2) {
                bytes.push_back(static_cast<char>((nibble(digits[index]) << 4) | nibble(digits[index + 1])));
            }
            return bytes;
        };
        auto source = hex("0101020e96010101403c0000011d017856341202000000000000");
        auto expected = hex("0101020c0e9601010101403c0000ffffffff1d017856341202000000000000000000");
        std::string target;
        if (packet_adapters::convertP1001ItemStackRequestBodyToP2225(source, target)
                != packet_adapters::ItemStackRequestConversionStatus::Converted || target != expected) { return false; }
        for (unsigned iteration = 0; iteration < 2; ++iteration) {
            auto native = MinecraftPackets::createPacket(MinecraftPacketIds::ItemStackRequest);
            if (!native) { return false; }
            ReadOnlyBinaryStream input(std::string_view(target), false);
            if (!native->_read(input) || input.mHasOverflowed || input.mReadPointer != target.size()) { return false; }
            BinaryStream written;
            native->write(written);
            if (written.mBuffer != expected) { return false; }
            target = written.mBuffer;
        }
        logger.info("MagicStar latest_inventory_request stage=native_verified requests=1 actions=2 bytes={} target_bytes={}",
            source.size(), target.size());
        ItemStack stone;
        stone.reinit(std::string_view{"minecraft:stone"}, 2, 0);
        if (stone.isNull()) { return false; }
        auto identity = resolveLatestStackRequestItem(stone.getId(), 0);
        if (!identity || identity->identifier != "minecraft:stone") {
            logger.warn("MagicStar latest_inventory_request stage=results_guard_rejected phase=item_identity resolved={} named={} item_id={}",
                identity.has_value(), identity && identity->identifier == "minecraft:stone", stone.getId());
            return false;
        }
        auto oldBlock = packet_adapters::projectP2225BlockNetworkIdToP1001(identity->blockNetworkId);
        if (!oldBlock) {
            logger.warn("MagicStar latest_inventory_request stage=results_guard_rejected phase=block_identity block_id={}", identity->blockNetworkId);
            return false;
        }
        auto signedVar = [](std::string& bytes, std::uint32_t bits) {
            packet_adapters::wire::appendVarUInt32(bytes, (bits << 1) ^ (0U - (bits >> 31)));
        };
        for (unsigned itemCount : {0U, 1U, 2U}) {
            std::string results("\1\1\1\x13", 4);
            packet_adapters::wire::appendVarUInt32(results, itemCount);
            std::string expectedResults("\1\1\1\x12\x14", 5);
            packet_adapters::wire::appendVarUInt32(expectedResults, itemCount);
            for (unsigned index = 0; index < itemCount; ++index) {
                signedVar(results, static_cast<std::uint32_t>(static_cast<std::int32_t>(stone.getId())));
                results.append("\2\0\0", 3);
                signedVar(results, *oldBlock);
                results.push_back(10); results.append(10, '\0');
                expectedResults.append("\1\1", 2);
                packet_adapters::wire::appendVarUInt32(expectedResults, 15);
                expectedResults.append("minecraft:stone");
                expectedResults.append("\0\2\0", 3);
                packet_adapters::wire::appendVarUInt32(expectedResults, identity->blockNetworkId);
                expectedResults.push_back(10); expectedResults.append(10, '\0');
            }
            results.append("\1\0\0\0\0\0", 6);
            expectedResults.append("\1\0\0\0\0\0", 6);
            auto resultStatus = packet_adapters::convertP1001ItemStackRequestBodyToP2225(
                results, target, nullptr, resolveLatestStackRequestItem);
            if (itemCount == 0) {
                if (resultStatus != packet_adapters::ItemStackRequestConversionStatus::Unsupported) { return false; }
                continue;
            }
            if (resultStatus != packet_adapters::ItemStackRequestConversionStatus::Converted || target != expectedResults) {
                logger.warn("MagicStar latest_inventory_request stage=results_guard_rejected phase=conversion items={} status={} bytes={} target_bytes={} expected_bytes={}",
                    itemCount, static_cast<int>(resultStatus), results.size(), target.size(), expectedResults.size());
                return false;
            }
            auto native = MinecraftPackets::createPacket(MinecraftPacketIds::ItemStackRequest);
            if (!native) { return false; }
            ReadOnlyBinaryStream input(std::string_view(target), false);
            if (!native->_read(input) || input.mHasOverflowed || input.mReadPointer != target.size()) {
                logger.warn("MagicStar latest_inventory_request stage=results_guard_rejected phase=native_read items={} consumed={} bytes={}",
                    itemCount, input.mReadPointer, target.size());
                return false;
            }
            BinaryStream written;
            native->write(written);
            if (written.mBuffer != expectedResults) {
                auto mismatch = std::mismatch(written.mBuffer.begin(), written.mBuffer.end(), expectedResults.begin(), expectedResults.end());
                logger.warn("MagicStar latest_inventory_request stage=results_guard_rejected phase=native_write items={} bytes={} expected_bytes={} common_prefix={}",
                    itemCount, written.mBuffer.size(), expectedResults.size(), static_cast<std::size_t>(mismatch.first - written.mBuffer.begin()));
                return false;
            }
            for (std::size_t end = 0; end < results.size(); ++end) {
                if (packet_adapters::convertP1001ItemStackRequestBodyToP2225(
                        std::string_view(results).substr(0, end), target, nullptr, resolveLatestStackRequestItem)
                        == packet_adapters::ItemStackRequestConversionStatus::Converted || target != expectedResults) { return false; }
            }
            logger.info("MagicStar latest_inventory_request stage=native_results_verified items={} bytes={} target_bytes={}",
                itemCount, results.size(), target.size());
        }
    } catch (...) {
        logger.warn("MagicStar latest_inventory_request stage=native_rejected");
        return false;
    }
    for (auto id : {MinecraftPacketIds::InventoryContent, MinecraftPacketIds::InventorySlot,
                    MinecraftPacketIds::ItemStackResponse}) {
        std::size_t bodySize = 0;
        std::size_t targetSize = 0;
        auto status = packet_adapters::P2225InventoryConversionStatus::Malformed;
        char const* phase = "factory";
        auto rejected = [&] {
            logger.warn("MagicStar latest_inventory stage=native_factory_rejected packet_id={} phase={} status={} bytes={} target_bytes={}",
                static_cast<int>(id), phase, static_cast<int>(status), bodySize, targetSize);
            return false;
        };
        try {
            auto native = MinecraftPackets::createPacket(id);
            if (!native || native->getId() != id) { return rejected(); }
            auto verify = [&] {
                phase = "write";
                BinaryStream body;
                native->write(body);
                bodySize = body.mBuffer.size();
                targetSize = 0;
                if (id == MinecraftPacketIds::InventorySlot) {
                    phase = "slot_container_byte";
                    auto window = static_cast<std::uint8_t>(static_cast<InventorySlotPacket const&>(*native).mInventoryId);
                    if (body.mBuffer.empty() || static_cast<std::uint8_t>(body.mBuffer.front()) != window) { return false; }
                }
                phase = "read_factory";
                auto decoded = MinecraftPackets::createPacket(id);
                if (!decoded || decoded->getId() != id) { return false; }
                phase = "read";
                ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
                if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != bodySize) { return false; }
                phase = "roundtrip";
                BinaryStream roundtrip;
                decoded->write(roundtrip);
                if (roundtrip.mBuffer != body.mBuffer) { return false; }
                phase = "conversion";
                std::string target;
                if (id == MinecraftPacketIds::InventoryContent) {
                    status = packet_adapters::convertP2225InventoryContentToP1001(body.mBuffer, target);
                } else if (id == MinecraftPacketIds::InventorySlot) {
                    status = packet_adapters::convertP2225InventorySlotToP1001(body.mBuffer, target);
                } else {
                    status = packet_adapters::convertP2225ItemStackResponseToP1001(body.mBuffer, target);
                }
                targetSize = target.size();
                if (status != packet_adapters::P2225InventoryConversionStatus::Converted) { return false; }
                if (id == MinecraftPacketIds::InventoryContent
                    && !static_cast<InventoryContentPacket const&>(*native).mSlots.get().empty()) {
                    phase = "nonempty_net_id";
                    auto const& slots = static_cast<InventoryContentPacket const&>(*decoded).mSlots.get();
                    if (slots.size() != 1 || slots.front().isNull() || slots.front().mStackSize != 2
                        || targetSize != bodySize + 1) { return false; }
                }
                return true;
            };
            if (!verify()) { return rejected(); }
            logger.info("MagicStar latest_inventory stage=native_factory_verified packet_id={} bytes={} target_bytes={}",
                static_cast<int>(id), bodySize, targetSize);
            if (id == MinecraftPacketIds::InventoryContent) {
                phase = "stone_init";
                ItemStack item;
                item.reinit(std::string_view{"minecraft:stone"}, 2, 0);
                if (item.isNull()) { return rejected(); }
                item.serverInitNetId();
                auto& content = static_cast<InventoryContentPacket&>(*native);
                content.mFullContainerName->mName = ContainerEnumName::InventoryContainer;
                content.mSlots.get().emplace_back(item);
                if (!verify()) { return rejected(); }
                logger.info("MagicStar latest_inventory stage=native_nonempty_verified packet_id={} bytes={} target_bytes={}",
                    static_cast<int>(id), bodySize, targetSize);
            }
        } catch (...) { return rejected(); }
    }
    return true;
}

bool MagicStar::validateLatestInventoryTransactionAbi() {
    using Status = packet_adapters::P2225InventoryConversionStatus;
    char const* phase = "factory";
    std::size_t bytes = 0;
    std::size_t targetBytes = 0;
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryTransaction);
        if (!native || native->getId() != MinecraftPacketIds::InventoryTransaction) { return false; }
        auto& transaction = static_cast<InventoryTransactionPacket&>(*native);
        auto verify = [&](unsigned expectedVariant, unsigned expectedActions) {
            phase = "native_roundtrip";
            BinaryStream body;
            native->write(body);
            bytes = body.mBuffer.size();
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryTransaction);
            if (!decoded) { return false; }
            ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != bytes) { return false; }
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            if (body.mBuffer != roundtrip.mBuffer) { return false; }
            phase = "conversion";
            std::string target;
            if (packet_adapters::convertP2225InventoryTransactionToP1001(body.mBuffer, target) != Status::Converted) { return false; }
            if (expectedActions == 0) {
                std::string inbound;
                if (packet_adapters::convertP1001InventoryTransactionBodyToP2225(target, inbound) != Status::Converted
                    || inbound != body.mBuffer) { return false; }
            }
            targetBytes = target.size();
            packet_adapters::detail::P2225InventoryCursor old(target);
            auto request = old.signed32();
            auto legacy = old.boolean();
            auto hasType = old.boolean();
            auto variant = old.var32();
            auto hasActions = old.boolean();
            auto actions = old.var32();
            if (request != 0 || legacy || !hasType || variant != expectedVariant || !hasActions || actions != expectedActions) {
                getSelf().getLogger().warn(
                    "MagicStar latest_transaction stage=guard_mismatch variant={} expected_variant={} actions={} expected_actions={} native_variant={} native_type={}",
                    variant, expectedVariant, actions, expectedActions, transaction.mVariantTransaction.get().index(),
                    transaction.mTransaction.get() ? static_cast<int>(transaction.mTransaction.get()->mType) : -1);
                return false;
            }
            if (!old.valid() || (expectedActions == 0 && !old.finished())) { return false; }
            if (targetBytes < bytes + 2 + expectedActions * 2) { return false; }
            getSelf().getLogger().info(
                "MagicStar latest_transaction stage=native_verified variant={} actions={} bytes={} target_bytes={}",
                expectedVariant, expectedActions, bytes, targetBytes);
            return true;
        };
        if (!verify(0, 0)) { throw 0; }
        transaction.mTransaction = ComplexInventoryTransaction::fromType(
            ComplexInventoryTransaction::Type::InventoryMismatch,
            std::get<NormalTransactionData>(transaction.mVariantTransaction.get()).mTransaction.get());
        transaction.mVariantTransaction.get().emplace<InventoryMismatchData>();
        if (!transaction.mTransaction.get()) { throw 0; }
        if (!verify(1, 0)) { throw 0; }
        transaction.mTransaction = ComplexInventoryTransaction::fromType(
            ComplexInventoryTransaction::Type::NormalTransaction, transaction.mTransaction.get()->mTransaction.get());
        transaction.mVariantTransaction.get().emplace<NormalTransactionData>();
        if (!transaction.mTransaction.get()) { throw 0; }
        ItemStack stone;
        stone.reinit(std::string_view{"minecraft:stone"}, 2, 0);
        if (stone.isNull()) { throw 0; }
        stone.serverInitNetId();
        ItemStack air;
        InventorySource source;
        source.mType = InventorySourceType::ContainerInventory;
        source.mContainerId = ContainerID::Inventory;
        source.mFlags = InventorySource::InventorySourceFlags::NoFlag;
        InventoryAction action(source, 0, stone, air);
        transaction.mTransaction.get()->mTransaction->addAction(action);
        if (!verify(0, 1)) { throw 0; }
        phase = "use_item_and_embedded";
        packet_adapters::P1001TransactionResolvers resolvers{
            resolveLatestStackRequestItem,
            [](auto const&) -> std::optional<std::uint32_t> { return 2150698529U; }
        };
        // Independent pinned Go writers generated these two standalone uses and
        // one input containing interaction, durability request and block actions.
        std::array fixtures{
            std::string_view("\x00\x00\x01\x02\x01\x00\x00\x01\x06\x80\x01\x09\x01\x00\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\xa1\x9c\xc4\x81\x08\x01\x00", 69),
            std::string_view("\x00\x00\x01\x02\x01\x00\x04\x01\x06\x80\x01\x09\x01\x00\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\xa1\x9c\xc4\x81\x08\x01\x00", 69),
            std::string_view("\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x80\x80\x80\xc0\x03\x01\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x11\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x02\x01\x06\x80\x01\x09\x02\x00\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\xa1\x9c\xc4\x81\x08\x01\x00\x05\x01\x0b\x00\x06\xfd\x01\x00\x00\x00\x00\x00\x04\x00\x06\x80\x01\x09\x02\x34\x06\x80\x01\x09\x02\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 180)
        };
        for (std::size_t index = 0; index < fixtures.size(); ++index) {
            auto id = index < 2 ? MinecraftPacketIds::InventoryTransaction : MinecraftPacketIds::PlayerAuthInputPacket;
            std::string converted;
            if (index < 2) {
                if (packet_adapters::convertP1001InventoryTransactionBodyToP2225(fixtures[index], converted, resolvers)
                    != Status::Converted) { throw 0; }
            } else {
                std::string frame("\x90\x01", 2);
                frame.append(fixtures[index]);
                if (packet_adapters::convertP1001PlayerAuthInputToP2225(frame, converted, resolvers)
                    != packet_adapters::PlayerAuthInputConversionStatus::Converted) { throw 0; }
                converted.erase(0, 2);
            }
            auto decoded = MinecraftPackets::createPacket(id);
            if (!decoded) { throw 0; }
            ReadOnlyBinaryStream input(std::string_view(converted), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != converted.size()) { throw 0; }
            BinaryStream written;
            decoded->write(written);
            if (written.mBuffer != converted) { throw 0; }
            if (index < 2) {
                std::string reply;
                if (packet_adapters::convertP2225InventoryTransactionToP1001(written.mBuffer, reply) != Status::Converted
                    || reply != fixtures[index]) { throw 0; }
            }
            getSelf().getLogger().info("MagicStar latest_transaction stage=native_use_verified sample={} bytes={} target_bytes={}",
                index, fixtures[index].size(), converted.size());
        }

        phase = "actor_interaction";
        std::array actorFixtures{
            std::string_view("\x00\x00\x01\x03\x01\x00\xc1\x02\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x3f\x00\x00\x00\x40\x00\x00\x40\x40\x00\x00\x00\x3f\x00\x00\x80\x3e\x00\x00\x00\xbf", 42),
            std::string_view("\x00\x00\x01\x03\x01\x00\xc1\x02\x02\x10\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x3f\x00\x00\x00\x40\x00\x00\x40\x40\x00\x00\x00\x3f\x00\x00\x80\x3e\x00\x00\x00\xbf", 58)
        };
        for (std::size_t index = 0; index < actorFixtures.size(); ++index) {
            std::string converted;
            packet_adapters::P1001ActorInteraction observed;
            if (packet_adapters::convertP1001InventoryTransactionBodyToP2225(actorFixtures[index], converted, resolvers, &observed)
                != Status::Converted || observed.runtimeId != 321 || observed.action != static_cast<int>(index)) { throw 0; }
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryTransaction);
            if (!decoded) { throw 0; }
            ReadOnlyBinaryStream input(std::string_view(converted), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != converted.size()) { throw 0; }
            auto const& payload = static_cast<InventoryTransactionPacket const&>(*decoded);
            if (payload.mVariantTransaction.get().index() != 3) { throw 0; }
            auto const& actor = std::get<ItemUseOnActorInventoryTransaction>(payload.mVariantTransaction.get());
            if (actor.mRuntimeId->rawID != 321 || static_cast<int>(actor.mActionType) != static_cast<int>(index)
                || static_cast<int>(actor.mHand) != 0 || actor.mSlot != (index == 0 ? 0 : 8)) { throw 0; }
            BinaryStream written;
            decoded->write(written);
            if (written.mBuffer != converted) { throw 0; }
            std::string reply;
            if (packet_adapters::convertP2225InventoryTransactionToP1001(written.mBuffer, reply) != Status::Converted
                || reply != actorFixtures[index]) { throw 0; }
            getSelf().getLogger().info("MagicStar latest_transaction stage=native_actor_verified action={} bytes={} target_bytes={}",
                index, actorFixtures[index].size(), converted.size());
        }

        phase = "release_and_auto";
        struct UsageFixture { MinecraftPacketIds id; std::string_view body; };
        std::array usageFixtures{
            UsageFixture{MinecraftPacketIds::InventoryTransaction, std::string_view("\x00\x00\x01\x04\x01\x00\x00\x00\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x3f\x00\x00\x00\x40\x00\x00\x40\x40", 44)},
            UsageFixture{MinecraftPacketIds::InventoryTransaction, std::string_view("\x00\x00\x01\x04\x01\x00\x02\x10\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x80\x3f\x00\x00\x00\x40\x00\x00\x40\x40", 44)},
            UsageFixture{MinecraftPacketIds::ItemStackRequest, std::string_view("\x01\x05\x01\x0d\x11\x01\x01\x01\x01\x01\x00\x00\x00\x02\x00\x00\x00\x00\x00", 19)}
        };
        for (std::size_t index = 0; index < usageFixtures.size(); ++index) {
            auto const& fixture = usageFixtures[index];
            std::string target;
            bool converted = fixture.id == MinecraftPacketIds::InventoryTransaction
                ? packet_adapters::convertP1001InventoryTransactionBodyToP2225(fixture.body, target, resolvers) == Status::Converted
                : packet_adapters::convertP1001ItemStackRequestBodyToP2225(fixture.body, target, nullptr, resolveLatestStackRequestItem)
                    == packet_adapters::ItemStackRequestConversionStatus::Converted;
            if (!converted) { throw 0; }
            auto decoded = MinecraftPackets::createPacket(fixture.id);
            if (!decoded) { throw 0; }
            ReadOnlyBinaryStream input(std::string_view(target), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != target.size()) { throw 0; }
            BinaryStream written;
            decoded->write(written);
            if (written.mBuffer != target) { throw 0; }
            if (fixture.id == MinecraftPacketIds::InventoryTransaction) {
                std::string reply;
                if (packet_adapters::convertP2225InventoryTransactionToP1001(written.mBuffer, reply) != Status::Converted
                    || reply != fixture.body) { throw 0; }
                auto const& payload = static_cast<InventoryTransactionPacket const&>(*decoded);
                if (payload.mVariantTransaction.get().index() != 4) { throw 0; }
                auto const& release = std::get<ItemReleaseInventoryTransaction>(payload.mVariantTransaction.get());
                if (static_cast<int>(release.mHand) != 0 || static_cast<int>(release.mActionType) != static_cast<int>(index)
                    || release.mSlot != (index == 0 ? 0 : 8)) { throw 0; }
            }
            getSelf().getLogger().info("MagicStar latest_usage stage=native_verified packet_id={} sample={} bytes={} target_bytes={}",
                static_cast<int>(fixture.id), index, fixture.body.size(), target.size());
        }

        phase = "sound";
        struct SoundFixture { MinecraftPacketIds id; std::string_view body; std::string_view legacy; };
        std::array soundFixtures{
            SoundFixture{MinecraftPacketIds::PlaySound, std::string_view("\x0a\x72\x65\x63\x6f\x72\x64\x2e\x63\x61\x74\x30\x80\x08\x4f\x00\x00\x80\x3f\x00\x00\x80\x3f\x01\x01\x01\x45\x01\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00\x00", 39), std::string_view("\x0a\x72\x65\x63\x6f\x72\x64\x2e\x63\x61\x74\x30\x80\x08\x4f\x00\x00\x80\x3f\x00\x00\x80\x3f\x01\x45\x01\x00\x00\x00\x00\x00\x00", 32)},
            SoundFixture{MinecraftPacketIds::ClientboundUpdateSoundData, std::string_view("\x45\x01\x00\x00\x00\x00\x00\x00\x00\x00", 10), std::string_view("\x45\x01\x00\x00\x00\x00\x00\x00\x04\x53\x74\x6f\x70", 13)},
            SoundFixture{MinecraftPacketIds::RecordStarted, std::string_view("\x06\x80\x01\x09\x45\x01\x00\x00\x00\x00\x00\x00", 12), std::string_view("", 0)},
            SoundFixture{MinecraftPacketIds::ClientboundUpdateSoundData, std::string_view("\x45\x01\x00\x00\x00\x00\x00\x00\x03\x03\x00\x00\x00\x40\x00\x00\x00\x00", 18), std::string_view("", 0)}
        };
        for (auto const& fixture : soundFixtures) {
            auto decoded = MinecraftPackets::createPacket(fixture.id);
            if (!decoded) { throw 0; }
            ReadOnlyBinaryStream input(fixture.body, false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != fixture.body.size()) { throw 0; }
            BinaryStream written;
            decoded->write(written);
            if (written.mBuffer != fixture.body) { throw 0; }
            std::string target;
            auto status = fixture.id == MinecraftPacketIds::PlaySound
                ? packet_adapters::convertP2225PlaySoundToP1001(fixture.body, target)
                : fixture.id == MinecraftPacketIds::ClientboundUpdateSoundData
                    ? packet_adapters::convertP2225SoundUpdateToP1001(fixture.body, target)
                    : packet_adapters::validateP2225RecordStartedForP1001(fixture.body);
            if (fixture.legacy.empty()) {
                if (status != packet_adapters::SoundConversionStatus::Omitted || !target.empty()) { throw 0; }
            } else if (status != packet_adapters::SoundConversionStatus::Converted || target != fixture.legacy) { throw 0; }
            getSelf().getLogger().info("MagicStar latest_sound stage=native_verified packet_id={} status={} bytes={} target_bytes={}",
                static_cast<int>(fixture.id), static_cast<int>(status), fixture.body.size(), target.size());
        }

        phase = "held_equipment";
        std::string equipment("\x1f", 1);
        equipment.append("\x11\x01\x00\x40\x00\x00\x01\x00\x0e\xa1\x9c\xc4\x81\x08\x0a\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 28);
        std::string equipped;
        if (packet_adapters::convertP1001MobEquipmentFrameToP2225(equipment, equipped, resolvers) != Status::Converted) { throw 0; }
        auto equipmentNative = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerEquipment);
        if (!equipmentNative) { throw 0; }
        ReadOnlyBinaryStream equipmentInput(std::string_view(equipped).substr(1), false);
        if (!equipmentNative->_read(equipmentInput) || equipmentInput.mHasOverflowed
            || equipmentInput.mReadPointer != equipped.size() - 1) { throw 0; }
        BinaryStream equipmentWritten;
        equipmentNative->write(equipmentWritten);
        std::string equipmentOld;
        if (equipmentWritten.mBuffer != std::string_view(equipped).substr(1)
            || packet_adapters::convertP2225MobEquipmentToP1001(equipmentWritten.mBuffer, equipmentOld) != Status::Converted
            || equipmentOld != std::string_view(equipment).substr(1)) { throw 0; }
        getSelf().getLogger().info("MagicStar latest_transaction stage=native_equipment_verified bytes={} target_bytes={}",
            equipment.size(), equipped.size());

        phase = "animate";
        std::array animations{
            std::string_view("\x01\xc5\x02\x00\x00\x00\x00\x00", 8),
            std::string_view("\x01\xc5\x02\x00\x00\x00\x00\x01\x05\x62\x75\x69\x6c\x64", 14),
            std::string_view("\x01\xc5\x02\x00\x00\x00\x00\x01\x04\x6d\x69\x6e\x65", 13)
        };
        for (auto old : animations) {
            std::string frame(1, '\x2c');
            frame.append(old);
            std::string target;
            if (packet_adapters::convertP1001AnimateFrameToP2225(frame, target)
                != packet_adapters::AnimateConversionStatus::Converted) { throw 0; }
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::Animate);
            if (!decoded) { throw 0; }
            ReadOnlyBinaryStream input(std::string_view(target).substr(1), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != target.size() - 1) { throw 0; }
            BinaryStream written;
            decoded->write(written);
            std::string legacy;
            if (written.mBuffer != std::string_view(target).substr(1)
                || packet_adapters::convertP2225AnimateToP1001(written.mBuffer, legacy)
                    != packet_adapters::AnimateConversionStatus::Converted || legacy != old) { throw 0; }
        }
        getSelf().getLogger().info("MagicStar latest_animate stage=native_verified samples=3");

        phase = "anvil_damage";
        static_assert(static_cast<int>(MinecraftPacketIds::AnvilDamage) == 141);
        std::array anvilFrames{
            std::string_view("\x8d\x01\x00\x00\x00\x00", 6),
            std::string_view("\x8d\x01\x01\x1e\x80\x01\x21", 7),
            std::string_view("\x8d\x79\xff\x01\x7f\xfe\x01", 7)
        };
        for (auto frame : anvilFrames) {
            phase = "anvil_convert";
            bytes = frame.size();
            std::string target;
            if (packet_adapters::convertP1001AnvilDamageFrameToP2225(frame, target)
                != packet_adapters::AnvilDamageConversionStatus::Converted
                || target.substr(0, 2) != frame.substr(0, 2) || target.substr(2) != frame.substr(3)) { throw 0; }
            targetBytes = target.size();
            phase = "anvil_factory";
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::AnvilDamage);
            if (!decoded) { throw 0; }
            phase = "anvil_read";
            ReadOnlyBinaryStream input(std::string_view(target).substr(2), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != target.size() - 2) { throw 0; }
            BinaryStream written;
            decoded->write(written);
            phase = "anvil_write";
            if (written.mBuffer != std::string_view(target).substr(2)) { throw 0; }
            phase = "anvil_legacy_control";
            if (frame == anvilFrames.front()) {
                auto unconverted = MinecraftPackets::createPacket(MinecraftPacketIds::AnvilDamage);
                if (!unconverted) { throw 0; }
                ReadOnlyBinaryStream legacy(frame.substr(2), false);
                if (unconverted->_read(legacy) && !legacy.mHasOverflowed
                    && legacy.mReadPointer == frame.size() - 2) { throw 0; }
            }
        }
        getSelf().getLogger().info("MagicStar latest_anvil stage=native_verified samples=3");

        return true;
    } catch (...) {}
    getSelf().getLogger().warn(
        "MagicStar latest_transaction stage=native_rejected phase={} bytes={} target_bytes={}",
        phase, bytes, targetBytes);
    return false;
}

bool MagicStar::validateLatestPlayerMovementAbi() {
    static_assert(static_cast<int>(MinecraftPacketIds::MovePlayer) == 19);
    static_assert(static_cast<int>(PlayerPositionModeComponent::PositionMode::Normal) == 0);
    static_assert(static_cast<int>(PlayerPositionModeComponent::PositionMode::Respawn) == 1);
    static_assert(static_cast<int>(PlayerPositionModeComponent::PositionMode::Teleport) == 2);
    static_assert(static_cast<int>(PlayerPositionModeComponent::PositionMode::OnlyHeadRot) == 3);
    std::size_t bodySize = 0;
    std::size_t targetSize = 0;
    auto status = packet_adapters::PlayerMovementConversionStatus::Malformed;
    char const* phase = "factory";
    auto rejected = [&] {
        getSelf().getLogger().warn("MagicStar latest_move_player stage=native_factory_rejected phase={} status={} bytes={} target_bytes={}",
            phase, static_cast<int>(status), bodySize, targetSize);
        return false;
    };
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::MovePlayer);
        if (!native || native->getId() != MinecraftPacketIds::MovePlayer) { return rejected(); }
        phase = "write";
        BinaryStream body;
        native->write(body);
        bodySize = body.mBuffer.size();
        phase = "read_factory";
        auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::MovePlayer);
        if (!decoded || decoded->getId() != MinecraftPacketIds::MovePlayer) { return rejected(); }
        phase = "read";
        ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
        if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != bodySize) { return rejected(); }
        phase = "roundtrip";
        BinaryStream roundtrip;
        decoded->write(roundtrip);
        if (roundtrip.mBuffer != body.mBuffer) { return rejected(); }
        phase = "conversion";
        std::string legacy;
        status = packet_adapters::convertP2225MovePlayerToP1001(body.mBuffer, legacy);
        targetSize = legacy.size();
        if (status != packet_adapters::PlayerMovementConversionStatus::Converted) { return rejected(); }
        phase = "layout";
        auto layout = packet_adapters::validateP2225MovePlayerBody(body.mBuffer);
        auto const& originalPayload = static_cast<MovePlayerPacket const&>(*native);
        auto const& decodedPayload = static_cast<MovePlayerPacket const&>(*decoded);
        if (!layout || targetSize + 1 != bodySize
            || layout->mode != static_cast<std::uint8_t>(originalPayload.mResetPosition)
            || layout->mode != static_cast<std::uint8_t>(decodedPayload.mResetPosition)
            || layout->hasTeleport != originalPayload.mTeleportData.get().has_value()
            || layout->hasTeleport != decodedPayload.mTeleportData.get().has_value()) { return rejected(); }
        phase = "reverse_conversion";
        std::string restored;
        status = packet_adapters::convertP1001MovePlayerBodyToP2225(legacy, restored);
        if (status != packet_adapters::PlayerMovementConversionStatus::Converted || restored != body.mBuffer) {
            return rejected();
        }
        getSelf().getLogger().info("MagicStar latest_move_player stage=native_factory_verified bytes={} target_bytes={} mode={}",
            bodySize, targetSize, static_cast<unsigned>(layout->mode));
        static_assert(static_cast<int>(MinecraftPacketIds::MoveDeltaActor) == 111);
        phase = "delta_native_roundtrip";
        auto verifyDelta = [&](std::string const& fixture, std::string const& expected) {
            auto delta = MinecraftPackets::createPacket(MinecraftPacketIds::MoveDeltaActor);
            if (!delta || delta->getId() != MinecraftPacketIds::MoveDeltaActor) { return false; }
            ReadOnlyBinaryStream seeded(std::string_view(fixture), false);
            if (!delta->_read(seeded) || seeded.mHasOverflowed || seeded.mReadPointer != fixture.size()) { return false; }
            BinaryStream written;
            delta->write(written);
            if (written.mBuffer != fixture) { return false; }
            auto reread = MinecraftPackets::createPacket(MinecraftPacketIds::MoveDeltaActor);
            if (!reread) { return false; }
            ReadOnlyBinaryStream inputAgain(std::string_view(written.mBuffer), false);
            if (!reread->_read(inputAgain) || inputAgain.mHasOverflowed
                || inputAgain.mReadPointer != fixture.size()) { return false; }
            BinaryStream rewritten;
            reread->write(rewritten);
            if (rewritten.mBuffer != fixture) { return false; }
            std::string target;
            return packet_adapters::convertP2225MoveActorDeltaToP1001(written.mBuffer, target)
                == packet_adapters::PlayerMovementConversionStatus::Converted && target == expected;
        };
        std::string emptyDelta(12, '\0');
        emptyDelta[0] = 1;
        if (!verifyDelta(emptyDelta, std::string("\x01\x00\x00", 3))) { return rejected(); }
        std::string headDelta = emptyDelta;
        headDelta[6] = 1;
        headDelta.insert(7, 1, '@');
        headDelta[8] = 1;
        headDelta.back() = 3;
        if (!verifyDelta(headDelta, std::string("\x01\x60\x00\x40", 4))) { return rejected(); }
        std::string fullDelta(1, '\x01');
        std::string expectedDelta("\x01\xff\x01", 3);
        for (unsigned field = 0; field < 6; ++field) {
            fullDelta.push_back(1);
            auto value = field < 3 ? std::string("\x00\x00\x80\x3f", 4) : std::string(1, '@');
            fullDelta.append(value);
            expectedDelta.append(value);
        }
        fullDelta.append("\x01\x01\x01\x00\x03", 5);
        if (!verifyDelta(fullDelta, expectedDelta)) { return rejected(); }
        fullDelta[fullDelta.size() - 2] = 1;
        std::string unchanged = "unchanged";
        if (packet_adapters::convertP2225MoveActorDeltaToP1001(fullDelta, unchanged)
                != packet_adapters::PlayerMovementConversionStatus::Unsupported || unchanged != "unchanged") {
            return rejected();
        }
        getSelf().getLogger().info("MagicStar latest_move_delta stage=native_factory_verified fixtures=3");
        return true;
    } catch (...) { return rejected(); }
}

bool MagicStar::validateLatestPlayerListAbi() {
    using Status = packet_adapters::PlayerListConversionStatus;
    using AddEntry = PlayerListPacketPayload::AddEntry;
    using RemoveEntry = PlayerListPacketPayload::RemoveEntry;
    static_assert(static_cast<int>(MinecraftPacketIds::PlayerList) == 63);
    std::size_t bodySize = 0;
    std::size_t targetSize = 0;
    auto status = Status::Malformed;
    char const* phase = "factory";
    auto rejected = [&] {
        getSelf().getLogger().warn(
            "MagicStar latest_player_list stage=native_factory_rejected phase={} status={} bytes={} target_bytes={}",
            phase, static_cast<int>(status), bodySize, targetSize);
        return false;
    };
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerList);
        if (!native || native->getId() != MinecraftPacketIds::PlayerList) { return rejected(); }
        auto& entries = static_cast<PlayerListPacket&>(*native).mEntries.get();
        auto verify = [&](std::span<std::uint8_t const> actions) {
            phase = "write";
            BinaryStream body;
            native->write(body);
            bodySize = body.mBuffer.size();
            phase = "read_factory";
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerList);
            if (!decoded || decoded->getId() != MinecraftPacketIds::PlayerList) { return false; }
            phase = "read";
            ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != bodySize) { return false; }
            phase = "roundtrip";
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            if (roundtrip.mBuffer != body.mBuffer) { return false; }
            phase = "conversion";
            std::vector<std::string> legacy;
            status = packet_adapters::convertP2225PlayerListToP1001(body.mBuffer, legacy);
            targetSize = 0;
            for (auto const& run : legacy) { targetSize += run.size(); }
            if (status != Status::Converted || legacy.size() != actions.size()) { return false; }
            phase = "layout";
            if (entries.empty()) { return legacy.size() == 1 && legacy.front() == std::string(2, '\0'); }
            // Read the actual native trust text; the guard never assigns trust or creates player identities.
            packet_adapters::detail::P2225RosterCursor source(body.mBuffer);
            if (source.var32() != entries.size()) { return false; }
            for (std::size_t i = 0; i < actions.size(); ++i) {
                auto variant = source.var32();
                auto action = source.byte();
                if (action != actions[i] || variant != (action == 0 ? 1U : 0U)) { return false; }
                (void)source.take(16);
                bool trusted = false;
                if (action == 0) {
                    (void)source.var<std::uint64_t>();
                    (void)source.slice();
                    (void)source.slice();
                    auto playFab = source.slice();
                    (void)source.slice();
                    (void)source.take(4);
                    packet_adapters::detail::P2225RosterBudget allowance{0};
                    packet_adapters::detail::P2225RosterWriter skin(allowance);
                    bool unsupported = false;
                    if (!packet_adapters::detail::copyP2225RosterSkin(source, skin, playFab, trusted, unsupported)
                        || unsupported || allowance.exceeded) { return false; }
                    for (unsigned b = 0; b < 3; ++b) { (void)source.boolean(); }
                    (void)source.take(4);
                }
                std::size_t offset = 1;
                auto count = packet_adapters::wire::readVarUInt<std::uint32_t>(legacy[i], offset);
                if (legacy[i].empty() || static_cast<std::uint8_t>(legacy[i][0]) != action || !count || *count != 1
                    || (action == 0 && (legacy[i].size() <= 2
                        || static_cast<std::uint8_t>(legacy[i].back()) != static_cast<unsigned>(trusted)))) { return false; }
            }
            return source.finished();
        };
        constexpr std::array<std::uint8_t, 1> add{0};
        if (!entries.empty() || !verify(add)) { return rejected(); }
        getSelf().getLogger().info(
            "MagicStar latest_player_list stage=native_factory_verified entries=0 groups=1 bytes={} target_bytes={}",
            bodySize, targetSize);
        PlayerListEntry entry;
        entry.mSkin = SerializedSkinRef::createTrustedDefaultSerializedSkin();
        auto factorySkinValid = entry.mSkin.get().isValid();
        entries.emplace_back(std::in_place_type<AddEntry>, entry);
        std::get<AddEntry>(entries.back()).mPlayFabId = entry.mPlayFabId;
        if (!verify(add)) { return rejected(); }
        getSelf().getLogger().info(
            "MagicStar latest_player_list stage=native_skin_verified entries=1 groups=1 bytes={} target_bytes={} skin_valid={}",
            bodySize, targetSize, factorySkinValid);
        RemoveEntry remove;
        remove.mAction = PlayerListPacketType::Remove;
        remove.mUUID = entry.mUUID;
        entries.emplace_back(std::in_place_type<RemoveEntry>, remove);
        entries.emplace_back(std::in_place_type<AddEntry>, entry);
        std::get<AddEntry>(entries.back()).mPlayFabId = entry.mPlayFabId;
        constexpr std::array<std::uint8_t, 3> mixed{0, 1, 0};
        if (!verify(mixed)) { return rejected(); }
        getSelf().getLogger().info(
            "MagicStar latest_player_list stage=native_mixed_verified entries=3 groups=3 bytes={} target_bytes={}",
            bodySize, targetSize);
        return true;
    } catch (...) { return rejected(); }
}

bool MagicStar::validateLatestBlockRegistryAbi() {
    NativeBlockRegistryFailure failure;
    try {
        auto level = ll::service::getLevel();
        if (level) {
            auto snapshot = captureNativeBlockRegistry(*level, getSelf().getDataDir() / "latest-block-registry.bin", failure);
            if (snapshot) {
                getSelf().getLogger().info(
                    "MagicStar latest_block_registry stage=native_registry_verified types={} states={} palette={} bytes={}",
                    snapshot->blockTypes, snapshot->states, snapshot->paletteType, snapshot->bytes);
                getSelf().getLogger().info(
                    "MagicStar latest_block_projection stage=native_source_verified states={}", snapshot->states);
                return true;
            }
        }
    } catch (...) {}
    getSelf().getLogger().warn(
        "MagicStar latest_block_registry stage=native_registry_rejected phase={} states={} block_type={} network_id={} canonical_hash={} computed_hash={} cached_hash={}",
        failure.phase, failure.states, failure.blockType, failure.networkId,
        failure.canonicalHash, failure.computedHash, failure.cachedHash);
    return false;
}

bool MagicStar::validateP2168StartGameAbi() {
    using Status = packet_adapters::StartGameConversionStatus;
    using namespace std::string_view_literals;
    struct Fixture { std::string_view nativeBody; std::string_view targetBody; Status expected; };
    // Independent fixed SDK writers: b36ddade9b46/2168 and312cf3a12c0e/2225.
    // Populated rules/NBT/definitions and all join sections distinguish these
    // controls from empty defaults; the final cases verify native-only refusal.
    static constexpr std::array<Fixture, 5> fixtures{{
        {
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\000\001\000\000\000\000\000\000\000\000\000"
            "\000\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000"
            "\000\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062"
            "\061\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\001\007\061\056\062\066\056\066\060\012"
            "\000\012\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\001\000\000\001\163\001\143\001\167\001\157"sv,
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\001\000\000\000\000\000\000\000\000\000\000"
            "\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000\000"
            "\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062\061"
            "\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\001\007\061\056\062\066\056\066\060\012\000"
            "\012\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\001\000\000\001\163\001\143\001\167\001\157"sv,
            Status::Converted},
        {
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\000\001\000\000\000\000\000\000\000\000\000"
            "\000\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000"
            "\000\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062"
            "\061\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\001\014\143\165\163\164\157\155\072\142\154\157"
            "\143\153\012\000\012\006\163\164\141\164\145\163\003\003\153\145\171\016\000\000\000\001\007\061\056\062\066\056\066\060\012\000"
            "\012\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\001\001\000\001\001\357\315\253\211\147\105\043\001\357\315\253\211\147\105\043\001\012"
            "\145\170\160\145\162\151\145\156\143\145\000\001\005\167\157\162\154\144\007\143\162\145\141\164\157\162\000\001\010\163\143\145"
            "\156\141\162\151\157\000\001\005\163\164\157\162\145\004\156\141\155\145\000\001\163\001\143\001\167\001\157"sv,
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\001\000\000\000\000\000\000\000\000\000\000"
            "\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000\000"
            "\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062\061"
            "\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\001\014\143\165\163\164\157\155\072\142\154\157\143"
            "\153\012\000\012\006\163\164\141\164\145\163\003\003\153\145\171\016\000\000\000\001\007\061\056\062\066\056\066\060\012\000\012"
            "\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\001\001\000\001\001\357\315\253\211\147\105\043\001\357\315\253\211\147\105\043\001\012\145"
            "\170\160\145\162\151\145\156\143\145\000\001\005\167\157\162\154\144\007\143\162\145\141\164\157\162\000\001\010\163\143\145\156"
            "\141\162\151\157\000\001\005\163\164\157\162\145\004\156\141\155\145\000\001\163\001\143\001\167\001\157"sv,
            Status::Converted},
        {
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\000\001\000\000\000\000\000\000\000\000\000"
            "\000\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000"
            "\000\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062"
            "\061\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\001\014\143\165\163\164\157\155\072\142\154\157"
            "\143\153\012\000\012\006\163\164\141\164\145\163\003\003\153\145\171\016\000\000\000\001\007\061\056\062\066\056\066\060\012\000"
            "\012\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\001\000\001\001\357\315\253\211\147\105\043\001\357\315\253\211\147\105\043\001\012"
            "\145\170\160\145\162\151\145\156\143\145\000\001\005\167\157\162\154\144\007\143\162\145\141\164\157\162\000\001\010\163\143\145"
            "\156\141\162\151\157\000\001\005\163\164\157\162\145\004\156\141\155\145\001\001\004\162\151\143\150\001\163\001\143\001\167\001"
            "\157"sv,
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\001\000\000\000\000\000\000\000\000\000\000"
            "\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000\000"
            "\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062\061"
            "\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\001\014\143\165\163\164\157\155\072\142\154\157\143"
            "\153\012\000\012\006\163\164\141\164\145\163\003\003\153\145\171\016\000\000\000\001\007\061\056\062\066\056\066\060\012\000\012"
            "\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\001\000\001\001\357\315\253\211\147\105\043\001\357\315\253\211\147\105\043\001\012\145"
            "\170\160\145\162\151\145\156\143\145\000\001\005\167\157\162\154\144\007\143\162\145\141\164\157\162\000\001\010\163\143\145\156"
            "\141\162\151\157\000\001\005\163\164\157\162\145\004\156\141\155\145\001\000\000\004\162\151\143\150\001\163\001\143\001\167\001"
            "\157"sv,
            Status::Converted},
        {
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\001\001\000\000\000\000\000\000\000\000\000"
            "\000\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000"
            "\000\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062"
            "\061\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\001\014\143\165\163\164\157\155\072\142\154\157"
            "\143\153\012\000\012\006\163\164\141\164\145\163\003\003\153\145\171\016\000\000\000\001\007\061\056\062\066\056\066\060\012\000"
            "\012\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\001\001\000\001\001\357\315\253\211\147\105\043\001\357\315\253\211\147\105\043\001\012"
            "\145\170\160\145\162\151\145\156\143\145\000\001\005\167\157\162\154\144\007\143\162\145\141\164\157\162\000\001\010\163\143\145"
            "\156\141\162\151\157\000\001\005\163\164\157\162\145\004\156\141\155\145\001\001\004\162\151\143\150\001\163\001\143\001\167\001"
            "\157"sv,
            ""sv,
            Status::UnsupportedWorld},
        {
            "\201\200\001\200\200\200\200\200\040\002\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\002\002\000\004\000\000\000\001\000\000\000\000\001\000\000\000\000\000\000\000\000\000"
            "\000\000\000\001\001\000\000\001\000\003\006\162\165\154\145\055\142\000\001\001\006\162\165\154\145\055\151\000\002\200\000\000"
            "\000\006\162\165\154\145\055\146\000\003\000\000\000\077\000\000\000\000\000\000\000\002\000\000\000\000\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\007\146\151\170\164\165\162\145\011\160\062"
            "\061\066\070\055\141\142\151\000\000\000\000\000\000\000\000\000\000\000\000\000\001\014\143\165\163\164\157\155\072\142\154\157"
            "\143\153\012\000\012\006\163\164\141\164\145\163\003\003\153\145\171\016\000\000\000\001\007\061\056\062\066\056\066\060\012\000"
            "\012\006\156\145\163\164\145\144\003\005\166\141\154\165\145\042\000\000\360\336\274\232\170\126\064\022\000\000\000\000\000\000"
            "\000\000\000\000\000\000\000\000\000\000\000\001\000\001\001\357\315\253\211\147\105\043\001\357\315\253\211\147\105\043\001\012"
            "\145\170\160\145\162\151\145\156\143\145\000\001\005\167\157\162\154\144\007\143\162\145\141\164\157\162\000\001\010\163\143\145"
            "\156\141\162\151\157\000\001\005\163\164\157\162\145\004\156\141\155\145\001\000\001\163\001\143\001\167\001\157"sv,
            ""sv,
            Status::UnsupportedWorld},
    }};
    std::size_t fixtureIndex = 0;
    std::string_view phase = "factory";
    std::size_t consumed = 0;
    std::size_t sourceBytes = 0;
    std::size_t encodedBytes = 0;
    std::size_t mismatch = 0;
    auto rejected = [&] {
        getSelf().getLogger().warn(
            "MagicStar p2168_start_game stage=native_codec_rejected fixture={} phase={} consumed={} source_bytes={} encoded_bytes={} mismatch={} route_enabled=0",
            fixtureIndex, phase, consumed, sourceBytes, encodedBytes, mismatch);
        return false;
    };
    try {
        for (auto const& fixture : fixtures) {
            sourceBytes = fixture.nativeBody.size();
            phase = "reference";
            std::string reference = "preserved";
            if (packet_adapters::convertP2225StartGameToP2168(fixture.nativeBody, reference) != fixture.expected
                || reference != (fixture.expected == Status::Converted
                    ? fixture.targetBody : std::string_view{"preserved"})) { return rejected(); }
            phase = "factory";
            auto native = MinecraftPackets::createPacket(MinecraftPacketIds::StartGame);
            if (!native) { return rejected(); }
            phase = "read";
            ReadOnlyBinaryStream input(fixture.nativeBody, false);
            auto read = native->_read(input);
            consumed = input.mReadPointer;
            if (!read || input.mHasOverflowed
                || input.mReadPointer != fixture.nativeBody.size()) { return rejected(); }
            phase = "rewrite";
            BinaryStream encoded;
            native->write(encoded);
            encodedBytes = encoded.mBuffer.size();
            mismatch = 0;
            while (mismatch < encodedBytes && mismatch < sourceBytes
                   && encoded.mBuffer[mismatch] == fixture.nativeBody[mismatch]) { ++mismatch; }
            // BDS expands a partial gamerule list to its registered defaults.
            // Require stability of its canonical body rather than the sparse seed.
            auto roundtrip = MinecraftPackets::createPacket(MinecraftPacketIds::StartGame);
            ReadOnlyBinaryStream canonicalInput(std::string_view(encoded.mBuffer), false);
            if (!roundtrip || !roundtrip->_read(canonicalInput) || canonicalInput.mHasOverflowed
                || canonicalInput.mReadPointer != encodedBytes) { return rejected(); }
            BinaryStream reencoded;
            roundtrip->write(reencoded);
            if (reencoded.mBuffer != encoded.mBuffer) { return rejected(); }
            phase = "conversion";
            std::string converted = "preserved";
            auto status = packet_adapters::convertP2225StartGameToP2168(encoded.mBuffer, converted);
            if (status != fixture.expected || (status != Status::Converted && converted != "preserved")) {
                return rejected();
            }
            if (status == Status::Converted) {
                phase = "wrapper";
                packet_adapters::P1001BodyPacket wrapped(*native, converted);
                BinaryStream body;
                wrapped.write(body);
                if (body.mBuffer != converted || wrapped.getId() != native->getId()
                    || wrapped.mPriority != native->mPriority || wrapped.mReliability != native->mReliability
                    || wrapped.mSenderSubId != native->mSenderSubId || wrapped.mHandler != native->mHandler
                    || wrapped.mIsHandled != native->mIsHandled || wrapped.mReceiveTimepoint != native->mReceiveTimepoint
                    || wrapped.mCompressible != native->mCompressible) { return rejected(); }
                phase = "fixture_export";
                // Only fixed synthetic factory objects reach this explicit isolated
                // diagnostic. Export them for the independent target SDK reader.
                auto directory = getSelf().getDataDir() / "p2168-startgame-codec";
                std::filesystem::create_directories(directory);
                std::ofstream nativeFile(directory / (std::to_string(fixtureIndex) + ".native.bin"), std::ios::binary);
                std::ofstream targetFile(directory / (std::to_string(fixtureIndex) + ".target.bin"), std::ios::binary);
                nativeFile.write(encoded.mBuffer.data(), static_cast<std::streamsize>(encoded.mBuffer.size()));
                targetFile.write(converted.data(), static_cast<std::streamsize>(converted.size()));
                nativeFile.close();
                targetFile.close();
                if (!nativeFile || !targetFile) { return rejected(); }
            }
            ++fixtureIndex;
        }
        getSelf().getLogger().info(
            "MagicStar p2168_start_game stage=native_codec_verified fixtures={} route_enabled=0", fixtures.size());
        return true;
    } catch (...) { return rejected(); }
}

bool MagicStar::validateP2168InitialWorldAbi() {
    using namespace std::string_view_literals;
    enum class Result { Converted, Unsupported, Rejected };
    struct Fixture {
        MinecraftPacketIds id;
        std::string_view name;
        std::string_view nativeBody;
        std::string_view targetBody;
        Result expected;
    };
    // Independent fixed SDK writers b36ddade9b46/2168 and312cf3a12c0e/2225.
    // Synthetic populated definitions/presets also exercise explicit refusal policy.
    static constexpr std::array<Fixture, 18> fixtures{{
        {MinecraftPacketIds::DimensionDataPacket, "dimension-empty",
            "\000"sv,
            "\000"sv, Result::Converted},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-standard",
            "\001\020\145\170\141\155\160\154\145\072\156\145\147\141\164\151\166\145\177\200\006\002\320\017\357\315\253\211\147\105\043\001"
            "\376\334\272\230\166\124\062\020\000\000\000"sv,
            "\001\020\145\170\141\155\160\154\145\072\156\145\147\141\164\151\166\145\200\005\177\002\320\017\357\315\253\211\147\105\043\001"
            "\376\334\272\230\166\124\062\020"sv, Result::Converted},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-populated",
            "\002\020\145\170\141\155\160\154\145\072\156\145\147\141\164\151\166\145\177\200\006\002\320\017\357\315\253\211\147\105\043\001"
            "\376\334\272\230\166\124\062\020\000\000\000\016\145\170\141\155\160\154\145\072\163\145\143\157\156\144\040\200\002\041\376\377"
            "\377\377\017\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020\000\000\000"sv,
            "\002\020\145\170\141\155\160\154\145\072\156\145\147\141\164\151\166\145\200\005\177\002\320\017\357\315\253\211\147\105\043\001"
            "\376\334\272\230\166\124\062\020\016\145\170\141\155\160\154\145\072\163\145\143\157\156\144\240\002\040\041\376\377\377\377\017"
            "\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020"sv, Result::Converted},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-min-edge",
            "\001\010\145\144\147\145\072\155\151\156\377\377\377\377\017\002\377\377\377\377\017\377\377\377\377\017\357\315\253\211\147\105"
            "\043\001\376\334\272\230\166\124\062\020\000\000\000"sv,
            "\001\010\145\144\147\145\072\155\151\156\375\377\377\377\017\377\377\377\377\017\377\377\377\377\017\377\377\377\377\017\357\315"
            "\253\211\147\105\043\001\376\334\272\230\166\124\062\020"sv, Result::Converted},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-max-edge",
            "\001\010\145\144\147\145\072\155\141\170\374\377\377\377\017\002\376\377\377\377\017\376\377\377\377\017\357\315\253\211\147\105"
            "\043\001\376\334\272\230\166\124\062\020\000\000\000"sv,
            "\001\010\145\144\147\145\072\155\141\170\376\377\377\377\017\374\377\377\377\017\376\377\377\377\017\376\377\377\377\017\357\315"
            "\253\211\147\105\043\001\376\334\272\230\166\124\062\020"sv, Result::Converted},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-overflow",
            "\001\010\157\166\145\162\146\154\157\167\376\377\377\377\017\002\000\322\017\357\315\253\211\147\105\043\001\376\334\272\230\166"
            "\124\062\020\000\000\000"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-zero-height",
            "\001\004\172\145\162\157\000\000\000\324\017\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020\000\000\000"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-negative-height",
            "\001\010\156\145\147\141\164\151\166\145\000\001\000\326\017\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020\000"
            "\000\000"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-biome",
            "\001\005\142\151\157\155\145\000\200\004\002\330\017\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020\020\155\151"
            "\156\145\143\162\141\146\164\072\160\154\141\151\156\163\000\000"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-cloud-height",
            "\001\005\143\154\157\165\144\000\200\004\002\332\017\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020\000\200\002"
            "\000"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::DimensionDataPacket, "dimension-render-clouds",
            "\001\006\143\154\157\165\144\163\000\200\004\002\334\017\357\315\253\211\147\105\043\001\376\334\272\230\166\124\062\020\000\000"
            "\001"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::CameraPresets, "camera-empty",
            "\000"sv,
            "\000"sv, Result::Converted},
        {MinecraftPacketIds::CameraPresets, "camera-populated",
            "\002\014\145\170\141\155\160\154\145\072\142\141\163\145\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000"
            "\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044"
            "\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000"
            "\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001"
            "\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\000\000\000\015\145\170\141\155\160\154\145\072\143\150\151\154"
            "\144\014\145\170\141\155\160\154\145\072\142\141\163\145\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000"
            "\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102"
            "\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000"
            "\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001"
            "\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\004\000\000"sv,
            "\002\014\145\170\141\155\160\154\145\072\142\141\163\145\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000"
            "\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044"
            "\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000"
            "\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001"
            "\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\000\015\145\170\141\155\160\154\145\072\143\150\151\154\144\014"
            "\145\170\141\155\160\154\145\072\142\141\163\145\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301"
            "\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000"
            "\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100"
            "\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000"
            "\000\120\101\000\000\140\101\001\000\000\170\101\001\004"sv, Result::Converted},
        {MinecraftPacketIds::CameraPresets, "camera-control-schemes",
            "\005\002\143\060\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000"
            "\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000"
            "\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000"
            "\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101"
            "\001\000\000\170\101\001\000\000\000\002\143\061\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264"
            "\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001"
            "\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320"
            "\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001"
            "\000\000\120\101\000\000\140\101\001\000\000\170\101\001\001\000\000\002\143\062\000\001\000\000\240\277\001\000\000\203\102\001"
            "\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000"
            "\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100"
            "\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154"
            "\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\002\000\000\002\143\063\000\001\000\000"
            "\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000"
            "\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001"
            "\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001"
            "\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\003\000"
            "\000\002\143\064\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000"
            "\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000"
            "\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000"
            "\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101"
            "\001\000\000\170\101\001\004\000\000"sv,
            "\005\002\143\060\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000"
            "\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000"
            "\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000"
            "\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101"
            "\001\000\000\170\101\001\000\002\143\061\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001"
            "\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001"
            "\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001"
            "\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000"
            "\120\101\000\000\140\101\001\000\000\170\101\001\001\002\143\062\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100"
            "\001\000\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000"
            "\000\044\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300"
            "\001\000\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151"
            "\155\001\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\002\002\143\063\000\001\000\000\240\277\001\000\000\203"
            "\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102"
            "\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000"
            "\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155"
            "\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\003\002\143\064\000\001\000\000"
            "\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000"
            "\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001"
            "\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001"
            "\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\004"sv, Result::Converted},
        {MinecraftPacketIds::CameraPresets, "camera-minimal",
            "\001\007\155\151\156\151\155\141\154\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"sv,
            "\001\007\155\151\156\151\155\141\154\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000\000"sv, Result::Converted},
        {MinecraftPacketIds::CameraPresets, "camera-inherit-no-parent",
            "\001\007\151\156\150\145\162\151\164\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000"
            "\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000"
            "\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000"
            "\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120"
            "\101\000\000\140\101\001\000\000\170\101\001\002\001\000"sv,
            "\001\007\151\156\150\145\162\151\164\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000"
            "\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000"
            "\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000"
            "\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120"
            "\101\000\000\140\101\001\000\000\170\101\001\002"sv, Result::Converted},
        {MinecraftPacketIds::CameraPresets, "camera-inherit-parent",
            "\001\007\151\156\150\145\162\151\164\014\145\170\141\155\160\154\145\072\142\141\163\145\001\000\000\240\277\001\000\000\203\102"
            "\001\000\000\160\100\001\000\000\264\301\001\000\200\366\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001"
            "\000\000\040\302\000\000\044\102\001\000\001\000\000\114\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000"
            "\100\000\000\100\300\001\000\000\320\100\001\000\000\052\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160"
            "\154\145\072\141\151\155\001\001\001\000\000\120\101\000\000\140\101\001\000\000\170\101\001\002\001\000"sv,
            ""sv, Result::Unsupported},
        {MinecraftPacketIds::CameraPresets, "camera-starting-rotation",
            "\001\005\163\164\141\162\164\000\001\000\000\240\277\001\000\000\203\102\001\000\000\160\100\001\000\000\264\301\001\000\200\366"
            "\102\001\000\000\000\076\001\001\001\000\000\240\302\000\000\242\102\001\000\000\040\302\000\000\044\102\001\000\001\000\000\114"
            "\101\001\000\000\300\077\000\000\020\300\001\000\000\200\277\000\000\000\100\000\000\100\300\001\000\000\320\100\001\000\000\052"
            "\303\001\000\000\052\103\001\001\001\001\001\001\013\145\170\141\155\160\154\145\072\141\151\155\001\001\001\000\000\120\101\000"
            "\000\140\101\001\000\000\170\101\001\002\000\001\000\000\064\302\000\000\264\102"sv,
            ""sv, Result::Unsupported},
    }};
    auto classify = [](auto status) {
        using Status = decltype(status);
        switch (status) {
        case Status::Converted: return Result::Converted;
        case Status::Unsupported: return Result::Unsupported;
        default: return Result::Rejected;
        }
    };
    std::string_view fixtureName;
    std::string_view phase = "factory";
    std::size_t consumed = 0;
    auto rejected = [&] {
        getSelf().getLogger().warn(
            "MagicStar p2168_initial_world stage=native_codec_rejected fixture={} phase={} consumed={} route_enabled=0",
            fixtureName, phase, consumed);
        return false;
    };
    try {
        {
            // Ask the native writer for the nested enum representation directly.
            fixtureName = "camera-native-aim-mode";
            phase = "native_writer";
            auto native = MinecraftPackets::createPacket(MinecraftPacketIds::CameraPresets);
            if (!native) { return rejected(); }
            std::string seed(25, '\0');
            seed[0] = '\1';
            ReadOnlyBinaryStream input(std::string_view(seed), false);
            if (!native->_read(input) || input.mHasOverflowed || input.mReadPointer != seed.size()) {
                return rejected();
            }
            auto& packet = static_cast<CameraPresetsPacket&>(*native);
            auto& preset = packet.mCameraPresets->mPresets->front();
            auto& aim = preset.mAimAssist->emplace();
            aim.mTargetMode->emplace(CameraAimAssist::TargetMode::Distance);
            BinaryStream encoded;
            native->write(encoded);
            auto directory = getSelf().getDataDir() / "p2168-initial-world-codec";
            std::filesystem::create_directories(directory);
            std::ofstream file(directory / "camera-native-aim-mode.native.bin", std::ios::binary);
            file.write(encoded.mBuffer.data(), static_cast<std::streamsize>(encoded.mBuffer.size()));
            file.close();
            if (!file) { return rejected(); }
            getSelf().getLogger().info(
                "MagicStar p2168_initial_world stage=native_camera_aim_exported bytes={} route_enabled=0",
                encoded.mBuffer.size());
        }
        for (auto const& fixture : fixtures) {
            fixtureName = fixture.name;
            consumed = 0;
            auto convert = [&](std::string_view body, std::string& output) {
                if (fixture.id == MinecraftPacketIds::DimensionDataPacket) {
                    return classify(packet_adapters::convertP2225DimensionDataToP2168(body, output));
                }
                return classify(packet_adapters::convertP2225CameraPresetsToP1001(body, output));
            };
            phase = "reference";
            std::string target = "preserved";
            if (convert(fixture.nativeBody, target) != fixture.expected
                || target != (fixture.expected == Result::Converted
                    ? fixture.targetBody : "preserved"sv)) { return rejected(); }
            phase = "factory";
            auto native = MinecraftPackets::createPacket(fixture.id);
            if (!native || native->getId() != fixture.id) { return rejected(); }
            phase = "read";
            ReadOnlyBinaryStream input(fixture.nativeBody, false);
            if (!native->_read(input) || input.mHasOverflowed
                || input.mReadPointer != fixture.nativeBody.size()) {
                consumed = input.mReadPointer;
                return rejected();
            }
            consumed = input.mReadPointer;
            phase = "rewrite";
            BinaryStream encoded;
            native->write(encoded);
            if (encoded.mBuffer != fixture.nativeBody) { return rejected(); }
            auto roundtrip = MinecraftPackets::createPacket(fixture.id);
            ReadOnlyBinaryStream canonicalInput(std::string_view(encoded.mBuffer), false);
            if (!roundtrip || !roundtrip->_read(canonicalInput) || canonicalInput.mHasOverflowed
                || canonicalInput.mReadPointer != encoded.mBuffer.size()) { return rejected(); }
            BinaryStream reencoded;
            roundtrip->write(reencoded);
            if (reencoded.mBuffer != encoded.mBuffer) { return rejected(); }
            phase = "conversion";
            target = "preserved";
            if (convert(encoded.mBuffer, target) != fixture.expected
                || target != (fixture.expected == Result::Converted
                    ? fixture.targetBody : "preserved"sv)) { return rejected(); }
            if (fixture.expected == Result::Converted) {
                phase = "wrapper";
                packet_adapters::P1001BodyPacket wrapped(*native, target);
                BinaryStream body;
                wrapped.write(body);
                if (body.mBuffer != target || wrapped.getId() != native->getId()
                    || wrapped.mPriority != native->mPriority || wrapped.mReliability != native->mReliability
                    || wrapped.mSenderSubId != native->mSenderSubId || wrapped.mHandler != native->mHandler
                    || wrapped.mIsHandled != native->mIsHandled || wrapped.mReceiveTimepoint != native->mReceiveTimepoint
                    || wrapped.mCompressible != native->mCompressible) { return rejected(); }
                // Export fixed synthetic controls for the independent target reader.
                phase = "fixture_export";
                auto directory = getSelf().getDataDir() / "p2168-initial-world-codec";
                std::filesystem::create_directories(directory);
                auto name = std::string(fixture.name);
                std::ofstream nativeFile(directory / (name + ".native.bin"), std::ios::binary);
                std::ofstream targetFile(directory / (name + ".target.bin"), std::ios::binary);
                nativeFile.write(encoded.mBuffer.data(), static_cast<std::streamsize>(encoded.mBuffer.size()));
                targetFile.write(target.data(), static_cast<std::streamsize>(target.size()));
                nativeFile.close();
                targetFile.close();
                if (!nativeFile || !targetFile) { return rejected(); }
            }
        }
        getSelf().getLogger().info(
            "MagicStar p2168_initial_world stage=native_codec_verified fixtures={} route_enabled=0", fixtures.size());
        return true;
    } catch (...) { return rejected(); }
}

bool MagicStar::validateLatestStartGameAbi() {
    if (!validateLatestResourcePacksAbi() || !validateLatestPlayerAuthInputAbi() || !validateLatestChunkAbi()
        || !validateLatestInventoryAbi() || !validateLatestPlayerMovementAbi() || !validateLatestPlayerListAbi()
        || !validateLatestInventoryTransactionAbi() || !validateLatestBlockRegistryAbi()) { return false; }
    try {
        // Latest ingress forwards LoadingScreenEnd unchanged; verify the native codec.
        for (auto body : {std::string_view("\x04\x00", 2),
                          std::string_view("\x04\x01\x2c\x01\x00\x00", 6)}) {
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ServerboundLoadingScreenPacket);
            if (!packet) { return false; }
            ReadOnlyBinaryStream input(body, false);
            if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != body.size()) { return false; }
            BinaryStream encoded;
            packet->write(encoded);
            if (encoded.mBuffer != body) { return false; }
        }
        getSelf().getLogger().info("MagicStar latest_loading_end stage=native_verified");
    } catch (...) { return false; }
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::CameraPresets);
        if (!native) { return false; }
        for (unsigned count = 0; count < 2; ++count) {
            if (count != 0) {
                std::string fixture(25, '\0');
                fixture[0] = '\1';
                ReadOnlyBinaryStream seeded(std::string_view(fixture), false);
                if (!native->_read(seeded) || seeded.mHasOverflowed || seeded.mReadPointer != fixture.size()) { return false; }
            }
            BinaryStream body;
            native->write(body);
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::CameraPresets);
            ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
            if (!decoded || !decoded->_read(input) || input.mHasOverflowed
                || input.mReadPointer != body.mBuffer.size()) { return false; }
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            std::string target;
            if (roundtrip.mBuffer != body.mBuffer
                || packet_adapters::convertP2225CameraPresetsToP1001(body.mBuffer, target)
                    != packet_adapters::CameraPresetsStatus::Converted
                || target.size() + 2 * count != body.mBuffer.size()) { return false; }
            if (count != 0) {
                for (std::size_t length = 0; length < body.mBuffer.size(); ++length) {
                    std::string preserved = "unchanged";
                    if (packet_adapters::convertP2225CameraPresetsToP1001(
                            std::string_view(body.mBuffer).substr(0, length), preserved)
                            == packet_adapters::CameraPresetsStatus::Converted || preserved != "unchanged") { return false; }
                }
                auto inherited = body.mBuffer;
                inherited[2] = '\1';
                inherited.insert(3, 1, 'p');
                inherited[inherited.size() - 2] = '\1';
                std::string preserved = "unchanged";
                if (packet_adapters::convertP2225CameraPresetsToP1001(inherited, preserved)
                        != packet_adapters::CameraPresetsStatus::Unsupported || preserved != "unchanged") { return false; }
            }
            getSelf().getLogger().info("MagicStar latest_camera stage=native_verified presets={} bytes={} target_bytes={}",
                                      count, body.mBuffer.size(), target.size());
        }
    } catch (...) { return false; }
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::CreativeContent);
        if (!native) { return false; }
        for (unsigned populated = 0; populated < 2; ++populated) {
            if (populated) {
                // Air must retain its native fields before conversion to the legacy short form.
                std::string fixture(18, '\0');
                fixture[0] = fixture[1] = fixture[9] = fixture[10] = '\1';
                ReadOnlyBinaryStream seeded(std::string_view(fixture), false);
                auto read = native->_read(seeded);
                if (!read || seeded.mHasOverflowed || seeded.mReadPointer != fixture.size()) {
                    getSelf().getLogger().warn("MagicStar latest_creative stage=seed_rejected consumed={} bytes={} overflow={}",
                                              seeded.mReadPointer, fixture.size(), seeded.mHasOverflowed);
                    return false;
                }
            }
            BinaryStream body;
            native->write(body);
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::CreativeContent);
            ReadOnlyBinaryStream input(std::string_view(body.mBuffer), false);
            if (!decoded || !decoded->_read(input) || input.mHasOverflowed
                || input.mReadPointer != body.mBuffer.size()) { return false; }
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            std::string target;
            if (roundtrip.mBuffer != body.mBuffer
                || packet_adapters::convertP2225CreativeContentToP1001(body.mBuffer, target)
                    != packet_adapters::P2225InventoryConversionStatus::Converted
                || target.size() != (populated ? 11U : 2U)) {
                getSelf().getLogger().warn("MagicStar latest_creative stage=conversion_rejected bytes={} target_bytes={}",
                                          body.mBuffer.size(), target.size());
                return false;
            }
            getSelf().getLogger().info("MagicStar latest_creative stage=native_verified populated={} bytes={} target_bytes={}",
                                      populated, body.mBuffer.size(), target.size());
        }
    } catch (...) { return false; }
    try {
        auto actor = MinecraftPackets::createPacket(MinecraftPacketIds::SetActorData);
        std::string fixture("\1\1\2\2\2\x0a\0\0\5", 9);
        ReadOnlyBinaryStream input(std::string_view(fixture), false);
        if (!actor || !actor->_read(input) || input.mHasOverflowed || input.mReadPointer != fixture.size()) { return false; }
        BinaryStream encoded;
        actor->write(encoded);
        std::string target;
        if (encoded.mBuffer != fixture
            || packet_adapters::convertP2225ActorDataToP1001(encoded.mBuffer, target)
                != packet_adapters::P2225ActorDataConversionStatus::Converted
            || target != std::string("\1\1\2\2\x0a\0\0\5", 8)) { return false; }
        getSelf().getLogger().info("MagicStar latest_actor_data stage=native_verified bytes=9 target_bytes=8");
    } catch (...) { return false; }
    try {
        auto actor = MinecraftPackets::createPacket(MinecraftPacketIds::AddActor);
        if (!actor) { return false; }
        std::string prefix(2, '\1');
        auto text = [&](std::string_view value) {
            packet_adapters::wire::appendVarUInt32(prefix, static_cast<std::uint32_t>(value.size()));
            prefix.append(value);
        };
        text("minecraft:pig");
        prefix.append(40, '\0');
        prefix.push_back(1);
        text("minecraft:health");
        prefix.append(12, '\0');
        std::string metadata("\1\2\2\2\x0a\0\0", 7);
        std::string links("\1\2\4\1\0\0", 6);
        links.append(4, '\0');
        auto fixture = prefix + metadata + links + '\0';
        auto expected = prefix + std::string("\1\2\2\x0a\0\0", 6) + links;
        ReadOnlyBinaryStream seeded(std::string_view(fixture), false);
        if (!actor->_read(seeded) || seeded.mHasOverflowed || seeded.mReadPointer != fixture.size()) {
            getSelf().getLogger().warn("MagicStar latest_add_actor stage=seed_rejected consumed={} bytes={}",
                seeded.mReadPointer, fixture.size());
            return false;
        }
        BinaryStream encoded;
        actor->write(encoded);
        std::string target;
        if (encoded.mBuffer != fixture
            || packet_adapters::convertP2225AddActorToP1001(encoded.mBuffer, target)
                != packet_adapters::P2225ActorDataConversionStatus::Converted || target != expected) { return false; }
        for (std::size_t end = 0; end < fixture.size(); ++end) {
            if (packet_adapters::convertP2225AddActorToP1001(std::string_view(fixture).substr(0, end), target)
                    == packet_adapters::P2225ActorDataConversionStatus::Converted || target != expected) { return false; }
        }
        getSelf().getLogger().info("MagicStar latest_add_actor stage=native_verified bytes={} target_bytes={}",
            fixture.size(), target.size());
    } catch (...) { return false; }
    try {
        auto inventory = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryContent);
        auto actor = MinecraftPackets::createPacket(MinecraftPacketIds::AddItemActor);
        if (!inventory || !actor) { return false; }
        ItemStack stone;
        stone.reinit(std::string_view{"minecraft:stone"}, 2, 0);
        if (stone.isNull()) { return false; }
        stone.serverInitNetId();
        static_cast<InventoryContentPacket&>(*inventory).mSlots.get().emplace_back(stone);
        BinaryStream inventoryBody;
        inventory->write(inventoryBody);
        packet_adapters::detail::P2225InventoryCursor itemCursor(inventoryBody.mBuffer);
        (void)itemCursor.var32();
        if (itemCursor.var32() != 1) { return false; }
        auto itemStart = itemCursor.offset();
        packet_adapters::detail::P2225InventoryWriter itemWriter;
        if (!packet_adapters::detail::copyP2225InventoryItem(itemCursor, itemWriter)) { return false; }
        auto item = itemCursor.since(itemStart);
        std::string prefix("\2\3", 2);
        std::string position(24, '\0');
        auto fixture = prefix + std::string(item) + position + std::string("\1\2\2\2\x0a\1", 6);
        ReadOnlyBinaryStream seeded(std::string_view(fixture), false);
        if (!actor->_read(seeded) || seeded.mHasOverflowed || seeded.mReadPointer != fixture.size()) { return false; }
        BinaryStream encoded;
        actor->write(encoded);
        std::string target;
        if (encoded.mBuffer != fixture
            || packet_adapters::convertP2225AddItemActorToP1001(encoded.mBuffer, target)
                != packet_adapters::P2225ActorDataConversionStatus::Converted) { return false; }
        auto expected = target;
        packet_adapters::detail::StartGameCursor legacy(target);
        legacy.var64(); legacy.var64();
        auto signedId = legacy.signed32();
        auto itemIdBits = static_cast<std::uint16_t>(static_cast<unsigned char>(item[0]))
            | (static_cast<std::uint16_t>(static_cast<unsigned char>(item[1])) << 8);
        if (signedId != std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(itemIdBits))
            || legacy.byte() != 2 || legacy.byte() != 0 || legacy.var32() != 0
            || !legacy.boolean()) { return false; }
        (void)legacy.signed32();
        auto projectedBlock = legacy.signed32();
        if (projectedBlock == 0) { return false; }
        for (std::size_t end = 0; end < fixture.size(); ++end) {
            if (packet_adapters::convertP2225AddItemActorToP1001(std::string_view(fixture).substr(0, end), target)
                    == packet_adapters::P2225ActorDataConversionStatus::Converted || target != expected) { return false; }
        }
        getSelf().getLogger().info("MagicStar latest_add_item stage=native_verified bytes={} target_bytes={}",
            fixture.size(), target.size());
    } catch (...) { return false; }
    try {
        // Distinguish public ingredient grammars against the installed native reader.
        for (unsigned candidate = 0; candidate < 2; ++candidate) {
            std::string fixture;
            fixture.push_back(0); // shaped vector
            fixture.push_back(1); // one shapeless recipe
            fixture.push_back(1); fixture.push_back('x');
            fixture.push_back(1); // one ingredient
            if (candidate == 0) {
                fixture.append("\0\xfe\xff\3\2", 5); // Go empty/aux/count
            } else {
                fixture.append("\0\0\1\0", 4); // variant/type/u16 stack
            }
            fixture.push_back(0); // results
            fixture.append(16, '\0');
            fixture.push_back(0); fixture.push_back(0); // tag/priority
            fixture.push_back(0); fixture.push_back(1); // absent unlock/net ID
            fixture.append(10, '\0'); // remaining vectors/clear
            auto native = MinecraftPackets::createPacket(MinecraftPacketIds::CraftingData);
            if (!native) { return false; }
            ReadOnlyBinaryStream input(std::string_view(fixture), false);
            auto read = native->_read(input);
            BinaryStream encoded;
            if (read && !input.mHasOverflowed && input.mReadPointer == fixture.size()) { native->write(encoded); }
            std::string target;
            packet_adapters::P2225CraftingDataDiagnostics diagnostics;
            auto converted = encoded.mBuffer == fixture
                && packet_adapters::convertP2225CraftingDataToP1001(encoded.mBuffer, target, &diagnostics)
                    == packet_adapters::P2225InventoryConversionStatus::Converted;
            if (candidate == 0 && (!converted || diagnostics.filteredAbsentUnlockCount != 1
                || target != std::string(5, '\0'))) { return false; }
            getSelf().getLogger().info(
                "MagicStar latest_crafting stage=ingredient_probe candidate={} consumed={} bytes={} overflow={} roundtrip={}",
                candidate, input.mReadPointer, fixture.size(), input.mHasOverflowed, encoded.mBuffer == fixture);
        }
    } catch (...) { return false; }
    try {
        auto canonical = MinecraftPackets::createPacket(MinecraftPacketIds::StartGame);
        if (!canonical || canonical->getId() != MinecraftPacketIds::StartGame) { return false; }
        auto& startGame = static_cast<StartGamePacket&>(*canonical);
        startGame.mBlockNetworkIdsAreHashes = true;
        startGame.mServerEnabledClientSideGeneration = false;
        BinaryStream disabled;
        canonical->write(disabled);
        std::string disabledOutput;
        packet_adapters::P2225StartGameRegistryFields disabledRegistry;
        auto disabledStatus = packet_adapters::convertP2225StartGameToP1001(disabled.mBuffer, disabledOutput, disabledRegistry);
        startGame.mServerEnabledClientSideGeneration = true;
        BinaryStream enabled;
        canonical->write(enabled);
        std::string enabledOutput;
        packet_adapters::P2225StartGameRegistryFields enabledRegistry;
        auto enabledStatus = packet_adapters::convertP2225StartGameToP1001(enabled.mBuffer, enabledOutput, enabledRegistry);
        if (disabledStatus != packet_adapters::StartGameConversionStatus::Converted
            || enabledStatus != packet_adapters::StartGameConversionStatus::Converted
            || disabled.mBuffer == enabled.mBuffer || disabledOutput != enabledOutput
            || disabledRegistry.checksum != static_cast<std::uint64_t>(startGame.mServerBlockTypeRegistryChecksum)
            || disabledRegistry.blockProperties != startGame.mBlockProperties.get().size() || !disabledRegistry.hashes
            || enabledRegistry.checksum != disabledRegistry.checksum
            || enabledRegistry.blockProperties != disabledRegistry.blockProperties || !enabledRegistry.hashes) {
            getSelf().getLogger().warn("MagicStar latest_start_game stage=factory_conversion_rejected status={} bytes={}",
                static_cast<int>(disabledStatus), disabled.mBuffer.size());
            return false;
        }
        startGame.mServerBlockTypeRegistryChecksum = packet_adapters::kP1001BlockStateChecksum;
        BinaryStream targetRegistry;
        canonical->write(targetRegistry);
        std::string targetRegistryOutput;
        packet_adapters::P2225StartGameRegistryFields targetRegistryFields;
        if (packet_adapters::convertP2225StartGameToP1001(targetRegistry.mBuffer, targetRegistryOutput, targetRegistryFields)
                != packet_adapters::StartGameConversionStatus::Converted
            || targetRegistryOutput != enabledOutput
            || targetRegistryFields.checksum != packet_adapters::kP1001BlockStateChecksum) { return false; }
        packet_adapters::P1001BodyPacket wrapper(*canonical, disabledOutput);
        BinaryStream wrapped;
        wrapper.write(wrapped);
        if (wrapped.mBuffer != disabledOutput || wrapper.getId() != canonical->getId()
            || wrapper.getName() != canonical->getName() || wrapper.mPriority != canonical->mPriority
            || wrapper.mReliability != canonical->mReliability || wrapper.mSenderSubId != canonical->mSenderSubId
            || wrapper.mIsHandled != canonical->mIsHandled || wrapper.mReceiveTimepoint != canonical->mReceiveTimepoint
            || wrapper.mHandler != canonical->mHandler || wrapper.mCompressible != canonical->mCompressible) { return false; }
        getSelf().getLogger().info("MagicStar latest_start_game stage=native_factory_verified bytes={} target_bytes={}",
            disabled.mBuffer.size(), disabledOutput.size());
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar latest_start_game stage=native_factory_rejected");
    return false;
}

bool ValidateLegacyLocatorBar(const LocatorBarPacket& packet) {
    constexpr std::size_t kMaxWaypoints = 40000;
    const auto& waypoints = *packet.mWaypoints;
    return waypoints.size() <= kMaxWaypoints && std::ranges::all_of(waypoints, [](const auto& waypoint) {
        return waypoint.mAction <= ServerWaypointGroup::Action::Update;
    });
}

template <typename NativeSend>
void DispatchLatestSend(
    MagicStar& plugin,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& selected,
    NativeSend&& origin
) {
    try {
        if (!plugin.IsLatestConnectionCurrent(source, selected)) { return; }
    } catch (...) { return; }
    auto id = packet.getId();
    auto disposition = selected.disposition;
    if (disposition == LatestStartGameDisposition::PassOriginal) { origin(source, packet, recipientSubId); return; }
    if (!selected.peer) { return; }
    if (selected.protocol == 2193) {
      if (recipientSubId != SubClientId::PrimaryClient ||
          packet.mSenderSubId != SubClientId::PrimaryClient) {
        return;
      }
      auto sendControl = [&] {
        try {
          if (plugin.IsLatestConnectionCurrent(source, selected))
            origin(source, packet, recipientSubId);
        } catch (...) {
          plugin.RejectLatestIngressSelection(selected);
        }
      };
      const auto wire_id = static_cast<std::uint32_t>(id);
      if (id == MinecraftPacketIds::PlaySound || id == MinecraftPacketIds::StopSound ||
          id == MinecraftPacketIds::ClientboundUpdateSoundData || id == MinecraftPacketIds::RecordStarted) {
        try {
          if (!plugin.P2193PlayNotificationRuntime(selected, id)) return;
          BinaryStream stream;
          packet.write(stream);
          auto sound = packet_adapters::PrepareP2193SoundPacket(wire_id, std::move(stream.mBuffer));
          if (!sound || !plugin.IsLatestConnectionCurrent(source, selected)) return;
          using Decision = P2193SoundDelivery::Decision;
          const auto decision = plugin.QueueP2193Sound(selected, packet, std::move(*sound));
          if (decision == Decision::QueueFull) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          if (decision != Decision::Drain) return;
          while (auto outgoing = plugin.NextP2193Sound(selected)) {
            if (!plugin.IsLatestConnectionCurrent(source, selected)) return;
            origin(source, *outgoing, recipientSubId);
          }
        } catch (...) {
          plugin.RejectLatestIngressSelection(selected);
        }
        return;
      }
      const auto notification = packet_adapters::P2193SharedPlayNotificationBody(wire_id);
      using BodyPolicy = packet_adapters::P2193NotificationBody;
      const bool chat_or_command = packet_adapters::IsP2193ChatCommandNotification(wire_id);
      const bool player_control = packet_adapters::IsP2193PlayerControlNotification(wire_id);
      const bool inventory_feedback = packet_adapters::IsP2193InventoryFeedbackPacket(wire_id);
      const bool pack_control = packet_adapters::IsP2193PackControlNotification(wire_id);
      const bool world_content = packet_adapters::IsP2193WorldContentNotification(wire_id);
      const bool dimension_transition = id == MinecraftPacketIds::ChangeDimension || id == MinecraftPacketIds::PlayerAction;
      const bool data_driven_ui = packet_adapters::IsP2193DataDrivenUiNotification(wire_id);
      const bool camera = packet_adapters::IsP2193CameraNotification(wire_id);
      if (notification != BodyPolicy::Unrouted || chat_or_command || player_control ||
          inventory_feedback || dimension_transition || pack_control || world_content || data_driven_ui || camera) {
        try {
          const auto runtime = plugin.P2193PlayNotificationRuntime(selected, id);
          if (!runtime) return;
          if (notification == BodyPolicy::Preserve || data_driven_ui) {
            if (id == MinecraftPacketIds::ShowStoreOffer &&
                static_cast<const ShowStoreOfferPacket&>(packet).mRedirectType >= ShowStoreOfferRedirectType::Count)
              return;
            if (id == MinecraftPacketIds::ClientboundDataStore &&
                static_cast<const ClientboundDataStorePacket&>(packet).mUpdates->size() >
                    packet_adapters::kP2193MaxDataStoreUpdates) return;
            if (id == MinecraftPacketIds::ClientboundDataDrivenUIShowScreen &&
                static_cast<const ClientboundDataDrivenUIShowScreenPacket&>(packet).mScreenId->size() >
                    packet_adapters::kP2193MaxDataDrivenScreenIdBytes) return;
            if (id == MinecraftPacketIds::ClientboundTextureShiftPacket &&
                static_cast<const ClientboundTextureShiftPacket&>(packet).mAction >
                    ClientboundTextureShiftPacketPayload::Action::Sync) return;
            if (id == MinecraftPacketIds::SetLastHurtBy) {
              const ActorType attacker = static_cast<const SetLastHurtByPacket&>(packet).mLastHurtBy;
              if (attacker == ActorType::Frostbite || attacker == ActorType::IceBall) return;
            }
            if (id == MinecraftPacketIds::LocatorBarPacket &&
                !ValidateLegacyLocatorBar(static_cast<const LocatorBarPacket&>(packet))) return;
            if (id == MinecraftPacketIds::StructureTemplateDataExportResponse &&
                static_cast<const StructureTemplateDataResponsePacket&>(packet).mResponseType >
                    StructureTemplateResponseType::Query) return;
            if (id == MinecraftPacketIds::NpcDialoguePacket) {
              using Action = NpcDialoguePacketPayload::NpcDialogueActionType;
              const Action action = static_cast<const NpcDialoguePacket&>(packet).mNpcDialogueActionType;
              if (action != Action::Open && action != Action::Close) return;
            }
            sendControl();
            return;
          }
          BinaryStream body;
          packet.write(body);
          if (chat_or_command) {
            std::string target;
            const auto valid = packet_adapters::ConvertP2225ChatCommandNotificationToP2193(
                wire_id, body.mBuffer, target);
            if (id == MinecraftPacketIds::AvailableCommands) {
              using Catalog = MagicStar::P2193CommandCatalog;
              if (!plugin.SetP2193CommandCatalog(selected, valid ? Catalog::Published : Catalog::Pending))
                return;
            }
            if (!valid) return;
            body.mBuffer.swap(target);
          } else if (player_control) {
            if (!packet_adapters::ValidateP2193PlayerControlNotification(wire_id, body.mBuffer, *runtime)) return;
          } else if (inventory_feedback) {
            std::string target;
            if (packet_adapters::ConvertP2225InventoryFeedbackToP2193(wire_id, body.mBuffer, target) !=
                packet_adapters::P2193InventoryStatus::Converted) return;
            body.mBuffer.swap(target);
          } else if (pack_control) {
            if (!packet_adapters::ValidateP2193PackControlNotification(wire_id, body.mBuffer)) return;
          } else if (camera) {
            if (!packet_adapters::ValidateP2193CameraNotification(wire_id, body.mBuffer)) return;
          } else if (world_content) {
            if (!packet_adapters::PrepareP2193WorldContentNotification(wire_id, body.mBuffer)) return;
          } else if (id == MinecraftPacketIds::ChangeDimension) {
            const auto change = ReadP2193DimensionChange(body.mBuffer);
            if (!change) {
              plugin.rejectLatestStartGame(source, recipientSubId, selected);
              return;
            }
            if (!plugin.PublishP2193DimensionChange(selected, *change)) return;
          } else if (id == MinecraftPacketIds::PlayerAction) {
            const auto action = packet_adapters::ReadP2225PlayerActionBody(body.mBuffer);
            if (!action || action->runtime_id != *runtime ||
                action->action != static_cast<std::int32_t>(PlayerActionType::ChangeDimensionAck)) return;
          } else if (!packet_adapters::ValidateP2193SharedPlayNotification(wire_id, body.mBuffer)) {
            return;
          }
          if (plugin.P2193PlayNotificationRuntime(selected, id) == runtime &&
              plugin.IsLatestConnectionCurrent(source, selected)) {
            packet_adapters::P1001BodyPacket validated(packet, std::move(body.mBuffer));
            origin(source, validated, recipientSubId);
          }
        } catch (...) {
          plugin.RejectLatestIngressSelection(selected);
        }
        return;
      }
      auto sendWorld = [&] {
        if (disposition == LatestStartGameDisposition::Reject) return;
        try {
          auto prepared = plugin.PrepareP2193WorldPacket(selected, packet);
          if (prepared.disposition == P2193WorldSendDisposition::Skip) return;
          if (prepared.packet && plugin.IsLatestConnectionCurrent(source, selected)) {
            origin(source, *prepared.packet, recipientSubId);
            if (prepared.published_on_send)
              plugin.CompleteP2193RecipeSend(selected, std::move(prepared.published_on_send));
            if (id == MinecraftPacketIds::JigsawStructureDataPacket || id == MinecraftPacketIds::VoxelShapesPacket ||
                id == MinecraftPacketIds::StartGame || id == MinecraftPacketIds::BiomeDefinitionList ||
                id == MinecraftPacketIds::AvailableActorIDList || id == MinecraftPacketIds::PlayStatus) {
              plugin.getSelf().getLogger().info("MagicStar p2193_join stage=sent sequence={} packet_id={}",
                                                selected.sequence, static_cast<int>(id));
            }
            return;
          }
          plugin.getSelf().getLogger().info("MagicStar p2193_join stage=egress_rejected sequence={} packet_id={}",
                                            selected.sequence, static_cast<int>(id));
        } catch (...) {}
        plugin.rejectLatestStartGame(source, recipientSubId, selected);
      };
      using Send = packet_adapters::P2193ServerSend;
      Send send;
      switch (id) {
        case MinecraftPacketIds::NetworkSettings:
          if (disposition == LatestStartGameDisposition::Negotiating) sendControl();
          return;
        case MinecraftPacketIds::Ping:
        case MinecraftPacketIds::SendPartyDestinationCookie:
          if (disposition == LatestStartGameDisposition::Joining) sendControl();
          return;
        case MinecraftPacketIds::ClientCacheMissResponsePacket:
          return; // The current route delivers only uncached chunks.
        case MinecraftPacketIds::PlayerVideoCapturePacket:
          return; // The pinned retail runtimes omit development capture.
        case MinecraftPacketIds::Disconnect: {
          auto reason = static_cast<DisconnectPacket const&>(packet).mReason;
          if (reason >= Connection::DisconnectFailReason::Unknown &&
              reason <= Connection::DisconnectFailReason::UnsupportedTransport) sendControl();
          return;
        }
        case MinecraftPacketIds::PlayStatus: {
          auto status = static_cast<PlayStatusPacket const&>(packet).mStatus;
          if (status == PlayStatus::PlayerSpawn) {
            sendWorld();
            return;
          }
          if (status != PlayStatus::LoginSuccess) {
            if (status >= PlayStatus::LoginFailedClientOld &&
                status <= PlayStatus::LoginFailedEditorMismatchVanillaToEditor) sendControl();
            return;
          }
          send = Send::LoginSuccess;
          break;
        }
        case MinecraftPacketIds::ServerToClientHandshake: send = Send::Challenge; break;
        case MinecraftPacketIds::ResourcePacksInfo: send = Send::Info; break;
        case MinecraftPacketIds::ResourcePackStack: send = Send::Stack; break;
        case MinecraftPacketIds::ResourcePackDataInfo: send = Send::DataInfo; break;
        case MinecraftPacketIds::ResourcePackChunkData: send = Send::Chunk; break;
        case MinecraftPacketIds::LeviLaminaRuntimePacket:
          try {
            if (plugin.CanOmitP2193Registration(selected)) {
              BinaryStream body;
              packet.write(body);
              if (packet_adapters::InspectP2168RuntimeRegistration(body.mBuffer) ==
                      packet_adapters::P2168OptionalBootstrapStatus::kOmitted &&
                  plugin.CanOmitP2193Registration(selected)) return;
            }
          } catch (...) {}
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        case MinecraftPacketIds::StartGame:
        case MinecraftPacketIds::ItemRegistryPacket:
        case MinecraftPacketIds::BiomeDefinitionList:
        case MinecraftPacketIds::InventoryTransaction:
        case MinecraftPacketIds::AvailableActorIDList:
        case MinecraftPacketIds::SyncActorProperty:
        case MinecraftPacketIds::PlayerList:
        case MinecraftPacketIds::PlayerSkin:
        case MinecraftPacketIds::Respawn:
        case MinecraftPacketIds::ChunkRadiusUpdated:
        case MinecraftPacketIds::NetworkChunkPublisherUpdate:
        case MinecraftPacketIds::FullChunkData:
        case MinecraftPacketIds::SubChunkPacket:
        case MinecraftPacketIds::JigsawStructureDataPacket:
        case MinecraftPacketIds::VoxelShapesPacket:
        case MinecraftPacketIds::SyncWorldClocks:
        case MinecraftPacketIds::DimensionDataPacket:
        case MinecraftPacketIds::LegacyTelemetryEvent:
        case MinecraftPacketIds::ClientboundAttributeLayerSyncPacket:
          sendWorld();
          return;
        default:
          if (IsP2193NativeWorldEnvironmentPacket(id) || IsP2193ActorPacket(id) ||
              IsP2193NativeMovementPacket(id) || IsP2193ItemBindingPacket(id) ||
              IsP2193BlockUpdatePacket(id) ||
              id == MinecraftPacketIds::ItemStackResponse) sendWorld();
          return;
      }
      try {
        BinaryStream body;
        const bool resource = send != Send::Challenge && send != Send::LoginSuccess;
        if (resource) packet.write(body);
        if (disposition == LatestStartGameDisposition::Joining &&
            plugin.AcceptP2193ServerSend(selected, send, body.mBuffer) &&
            plugin.IsLatestConnectionCurrent(source, selected)) {
          if (resource) {
            packet_adapters::P1001BodyPacket validated(packet, std::move(body.mBuffer));
            origin(source, validated, recipientSubId);
          } else {
            origin(source, packet, recipientSubId);
          }
          if ((send == Send::LoginSuccess || send == Send::Info || send == Send::Stack) &&
              plugin.IsLatestConnectionCurrent(source, selected))
            plugin.getSelf().getLogger().info("MagicStar p2193_resource stage=sent sequence={} packet_id={}",
                                             selected.sequence, static_cast<int>(id));
          return;
        }
      } catch (...) {
      }
      plugin.rejectLatestStartGame(source, recipientSubId, selected);
      return;
    }
    if (id == MinecraftPacketIds::PlayStatus || id == MinecraftPacketIds::Disconnect) {
        // Rejection emits these controls; routing them back into rejection would recurse.
        std::optional<packet_adapters::P1001BodyPacket> projected;
        if (id == MinecraftPacketIds::Disconnect && selected.protocol == 2168) {
          try {
            BinaryStream stream;
            packet.write(stream);
            std::string target;
            if (packet_adapters::ProjectP2225DisconnectReasonToP2168(
                    stream.mBuffer, target)) {
              projected.emplace(packet, std::move(target));
            }
          } catch (...) {
            // Keep the native terminal control available if projection fails.
          }
        }
        if (plugin.IsLatestConnectionCurrent(source, selected)) {
          const Packet& control = projected ? static_cast<const Packet&>(*projected) : packet;
          origin(source, control, recipientSubId);
          if (selected.protocol == 2168 && recipientSubId == SubClientId::PrimaryClient &&
              packet.mSenderSubId == SubClientId::PrimaryClient && id == MinecraftPacketIds::PlayStatus &&
              static_cast<const PlayStatusPacket&>(packet).mStatus == PlayStatus::PlayerSpawn) {
            plugin.MarkP2168SpawnForwarded(selected);
          }
        }
        return;
    }
    if (id == MinecraftPacketIds::NetworkSettings) {
      if (disposition == LatestStartGameDisposition::Negotiating &&
          static_cast<unsigned>(recipientSubId) == 0 &&
          static_cast<unsigned>(packet.mSenderSubId) == 0 &&
          plugin.IsLatestConnectionCurrent(source, selected)) {
        origin(source, packet, recipientSubId);
      }
      return;
    }
    if (disposition == LatestStartGameDisposition::Negotiating) {
      return;
    }
    // A login-only 1001 canary can forward native login traffic before world
    // readiness. Prepared and closing records must not use that fallback.
    if (disposition == LatestStartGameDisposition::Reject &&
        !plugin.IsLatestLoginCurrent(selected, LatestLoginState::Forwarded)) {
      return;
    }
    plugin.observeLatestJoinSend(source, selected, id);
    if (id != MinecraftPacketIds::StartGame && id != MinecraftPacketIds::ResourcePacksInfo
        && id != MinecraftPacketIds::ResourcePackStack && id != MinecraftPacketIds::FullChunkData
        && id != MinecraftPacketIds::SubChunkPacket && id != MinecraftPacketIds::ClientCacheMissResponsePacket
        && id != MinecraftPacketIds::InventoryContent && id != MinecraftPacketIds::InventorySlot
        && id != MinecraftPacketIds::ItemStackResponse && id != MinecraftPacketIds::MovePlayer
        && id != MinecraftPacketIds::PlayerList && id != MinecraftPacketIds::InventoryTransaction
        && id != MinecraftPacketIds::PlayerEquipment
        && id != MinecraftPacketIds::Animate
        && id != MinecraftPacketIds::PlaySound && id != MinecraftPacketIds::ClientboundUpdateSoundData
        && id != MinecraftPacketIds::RecordStarted
        && id != MinecraftPacketIds::UpdateBlock && id != MinecraftPacketIds::UpdateBlockSynced
        && id != MinecraftPacketIds::UpdateSubChunkBlocks && id != MinecraftPacketIds::CameraPresets
        && id != MinecraftPacketIds::CreativeContent && id != MinecraftPacketIds::CraftingData
        && id != MinecraftPacketIds::SetActorData && id != MinecraftPacketIds::AddActor
        && id != MinecraftPacketIds::AddItemActor
        && id != MinecraftPacketIds::MoveDeltaActor) {
        if (selected.protocol == 1001) { origin(source, packet, recipientSubId); return; }
    }
    std::optional<packet_adapters::P1001BodyPacket> converted;
    bool omitted = false;
    std::uint64_t forwardedRuntimeId = 0;
    std::optional<std::int64_t> forwardedUniqueId;
    if (selected.protocol == 2168) {
      if (id == MinecraftPacketIds::PlayerVideoCapturePacket) {
        // The pinned retail runtimes do not implement development capture.
        return;
      }
      try {
        if (id == MinecraftPacketIds::ContainerOpen ||
            id == MinecraftPacketIds::ContainerClose) {
          if (disposition != LatestStartGameDisposition::Convert ||
              static_cast<unsigned>(recipientSubId) != 0 ||
              static_cast<unsigned>(packet.mSenderSubId) != 0) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          const auto type = id == MinecraftPacketIds::ContainerOpen
                                ? static_cast<const ContainerOpenPacket&>(packet)
                                      .mType
                                : static_cast<const ContainerClosePacket&>(packet)
                                      .mContainerType;
          if (!packet_adapters::IsP2168ContainerType(
                  static_cast<std::int8_t>(type)) ||
              !plugin.IsLatestConnectionCurrent(source, selected)) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          origin(source, packet, recipientSubId);
          return;
        }
        if (packet_adapters::IsP2168NativeBootstrapPacket(
                static_cast<std::uint32_t>(id))) {
          if (id == MinecraftPacketIds::ActorEvent) {
            const auto& event = static_cast<const ActorEventPacket&>(packet);
            if (!packet_adapters::IsP2168ActorEvent(
                    static_cast<std::uint8_t>(event.mEventId), event.mData,
                    selected.item_binding.get())) {
              plugin.rejectLatestStartGame(source, recipientSubId, selected);
              return;
            }
          }
          if (disposition != LatestStartGameDisposition::Convert ||
              static_cast<unsigned>(recipientSubId) != 0 ||
              static_cast<unsigned>(packet.mSenderSubId) != 0 ||
              !plugin.IsLatestConnectionCurrent(source, selected)) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          if (id == MinecraftPacketIds::PlayerAction &&
              static_cast<const PlayerActionPacket&>(packet).mAction !=
                  PlayerActionType::ChangeDimensionAck) {
            return;
          }
          if (id == MinecraftPacketIds::SetLastHurtBy) {
            const auto& hurt = static_cast<const SetLastHurtByPacket&>(packet);
            // These are the only native ActorType additions after 2168.
            // Omit the notification instead of naming a different attacker.
            if (hurt.mLastHurtBy == ActorType::Frostbite ||
                hurt.mLastHurtBy == ActorType::IceBall) {
              return;
            }
          }
          if (id == MinecraftPacketIds::SetDefaultGameType) {
            const auto type = static_cast<const SetDefaultGameTypePacket&>(packet)
                                  .mDefaultGameType;
            if (type == GameType::Undefined) return;
            if (!packet_adapters::IsP2168DefaultGameType(
                    static_cast<std::int32_t>(type))) {
              plugin.rejectLatestStartGame(source, recipientSubId, selected);
              return;
            }
          }
          if (id == MinecraftPacketIds::CommandOutput) {
            const auto& output = static_cast<const CommandOutputPacket&>(packet);
            if (!packet_adapters::IsP2168CommandOutput(
                    static_cast<std::uint8_t>(output.mOriginData->mType),
                    static_cast<std::int32_t>(output.mOutput->mType))) {
              // Preserve origin identity: an unsupported notification cannot be
              // re-labelled as output from this player.
              return;
            }
          }
          if (id == MinecraftPacketIds::CompletedUsingItem) {
            const auto& use = static_cast<const CompletedUsingItemPacket&>(packet);
            if (!selected.item_binding ||
                !packet_adapters::IsP2168CompletedItemUse(
                    use.mItemId, use.mItemUseMethod, *selected.item_binding)) {
              plugin.rejectLatestStartGame(source, recipientSubId, selected);
              return;
            }
          }
          if (id == MinecraftPacketIds::ContainerRegistryCleanup) {
            const auto& cleanup =
                static_cast<const ContainerRegistryCleanupPacket&>(packet);
            for (const auto& container : *cleanup.mRemovedContainers) {
              if (static_cast<unsigned>(container.mName) > 66) {
                plugin.rejectLatestStartGame(source, recipientSubId, selected);
                return;
              }
            }
          }
          if (id == MinecraftPacketIds::MovementEffect) {
            const auto effect = static_cast<const MovementEffectPacket&>(packet).mEffectType;
            if (effect < MovementEffectType::GlideBoost || effect > MovementEffectType::GeyserBoost) {
              plugin.rejectLatestStartGame(source, recipientSubId, selected);
              return;
            }
          }
          if (id == MinecraftPacketIds::ClientboundControlSchemeSetPacket &&
              static_cast<const ClientboundControlSchemeSetPacket&>(packet).mControlScheme >
                  ControlScheme::Scheme::PlayerRelativeStrafe) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          if ((id == MinecraftPacketIds::ShowStoreOffer &&
               static_cast<const ShowStoreOfferPacket&>(packet).mRedirectType >= ShowStoreOfferRedirectType::Count) ||
              (id == MinecraftPacketIds::AgentAnimation &&
               static_cast<const AgentAnimationPacket&>(packet).mAnim > AgentAnimation::Shrug)) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          if (id == MinecraftPacketIds::StructureTemplateDataExportResponse &&
              static_cast<const StructureTemplateDataResponsePacket&>(packet).mResponseType >
                  StructureTemplateResponseType::Query) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          if (id == MinecraftPacketIds::ClientboundDataStore) {
            constexpr std::size_t kMaxUpdates = 500;
            const auto& updates = *static_cast<const ClientboundDataStorePacket&>(packet).mUpdates;
            if (updates.size() > kMaxUpdates) return;
          }
          if (id == MinecraftPacketIds::ClientboundDataDrivenUIShowScreen) {
            constexpr std::size_t kMaxScreenIdBytes = 500;
            const auto& screen_id = *static_cast<const ClientboundDataDrivenUIShowScreenPacket&>(packet).mScreenId;
            if (screen_id.size() > kMaxScreenIdBytes) return;
          }
          if (id == MinecraftPacketIds::ClientboundTextureShiftPacket &&
              static_cast<const ClientboundTextureShiftPacket&>(packet).mAction >
                  ClientboundTextureShiftPacketPayload::Action::Sync) {
            return;
          }
          if (id == MinecraftPacketIds::PlayerLocation) {
            using Location = PlayerLocationPacketPayload;
            const auto& location = *static_cast<const PlayerLocationPacket&>(packet).mLocation;
            // Both native readers check the inner type against the wire variant.
            if (const auto* coordinates = std::get_if<Location::CoordinatesLocation>(&location)) {
              if (coordinates->mType != Location::Type::Coordinates) return;
            } else {
              const auto* hidden = std::get_if<Location::HiddenLocation>(&location);
              if (!hidden || hidden->mType != Location::Type::Hide) return;
            }
          }
          if (id == MinecraftPacketIds::LocatorBarPacket) {
            if (!ValidateLegacyLocatorBar(static_cast<const LocatorBarPacket&>(packet))) return;
            if (!plugin.IsLatestConnectionCurrent(source, selected)) {
              plugin.rejectLatestStartGame(source, recipientSubId, selected);
              return;
            }
          }
          origin(source, packet, recipientSubId);
          return;
        }
        if (id == MinecraftPacketIds::SetPlayerFurnaceOptions) {
          if (disposition != LatestStartGameDisposition::Convert ||
              static_cast<unsigned>(recipientSubId) != 0 ||
              static_cast<unsigned>(packet.mSenderSubId) != 0 ||
              !plugin.IsLatestConnectionCurrent(source, selected)) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          BinaryStream stream;
          packet.write(stream);
          if (packet_adapters::InspectP2168FurnaceOptions(stream.mBuffer) !=
                  packet_adapters::P2168OptionalBootstrapStatus::kOmitted ||
              !plugin.IsLatestConnectionCurrent(source, selected)) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
          }
          return;
        }
        if (id == MinecraftPacketIds::LeviLaminaRuntimePacket) {
          if (static_cast<unsigned>(recipientSubId) != 0 ||
              static_cast<unsigned>(packet.mSenderSubId) != 0 ||
              !plugin.IsP2168BootstrapAnnouncementCurrent(source, selected)) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          BinaryStream stream;
          packet.write(stream);
          if (packet_adapters::InspectP2168RuntimeRegistration(
                  stream.mBuffer) !=
                  packet_adapters::P2168OptionalBootstrapStatus::kOmitted ||
              !plugin.IsP2168BootstrapAnnouncementCurrent(source, selected)) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
          }
          return;
        }
      } catch (...) {
        plugin.rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      if (id == MinecraftPacketIds::ItemRegistryPacket) {
        try {
          // A single binding is published for the primary player's connection.
          if (disposition != LatestStartGameDisposition::Convert ||
              recipientSubId != SubClientId::PrimaryClient ||
              packet.mSenderSubId != SubClientId::PrimaryClient) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          BinaryStream stream;
          packet.write(stream);
          packet_adapters::P2168PreparedItemRegistry prepared;
          if (packet_adapters::PrepareP2168ItemRegistry(
                  stream.mBuffer, Sha256Lowercase, prepared) !=
              packet_adapters::P2168ItemRegistryStatus::Converted) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          packet_adapters::P1001BodyPacket registry_packet(
              packet, std::move(prepared.body));
          const auto binding = std::move(prepared.binding);
          if (!plugin.BeginP2168ItemRegistrySend(source, selected) ||
              !plugin.IsLatestConnectionCurrent(source, selected)) {
            plugin.rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          // The native send runs without the ingress lock; publication rechecks
          // this generation.
          origin(source, registry_packet, recipientSubId);
          std::size_t flushed = 0;
          for (;;) {
            P2168InventoryBatch pending;
            if (!plugin.CommitP2168ItemRegistrySend(source, selected, binding, pending)) {
              plugin.rejectLatestStartGame(source, recipientSubId, selected);
              return;
            }
            if (pending.empty()) break;
            for (const auto& saved : pending) {
              std::string target;
              const auto status = ConvertP2168BoundInventory(saved->getId(), saved->body(), target, *binding);
              if (status != packet_adapters::P2168InventoryStatus::Converted ||
                  !plugin.IsLatestConnectionCurrent(source, selected)) {
                plugin.getSelf().getLogger().warn(
                    "MagicStar p2168_join stage=deferred_inventory_rejected sequence={} packet_id={} bytes={} status={}",
                    selected.sequence, static_cast<int>(saved->getId()), saved->body().size(), static_cast<int>(status));
                plugin.rejectLatestStartGame(source, recipientSubId, selected);
                return;
              }
              packet_adapters::P1001BodyPacket projected(*saved, std::move(target));
              origin(source, projected, recipientSubId);
              ++flushed;
            }
          }
          if (flushed) {
            plugin.getSelf().getLogger().info("MagicStar p2168_join stage=inventory_flushed sequence={} packets={}",
                                              selected.sequence, flushed);
          }
        } catch (...) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
        }
        return;
      }
      try {
        std::shared_ptr<const packet_adapters::P2168RecipeCatalog> next_catalog;
        if (disposition == LatestStartGameDisposition::Convert) {
          std::optional<BinaryStream> stream;
          const auto nativeBody = [&]() -> std::string& {
            if (!stream) {
              stream.emplace();
              packet.write(*stream);
            }
            return stream->mBuffer;
          };
          std::string target;
          bool success = false;
          switch (id) {
            case MinecraftPacketIds::PrimitiveShapesPacket:
              success = recipientSubId == SubClientId::PrimaryClient &&
                        packet.mSenderSubId == SubClientId::PrimaryClient &&
                        packet_adapters::ConvertP2225PrimitiveShapesToP2168(
                            nativeBody(), target);
              break;
            case MinecraftPacketIds::ClientboundAttributeLayerSyncPacket: {
              if (recipientSubId != SubClientId::PrimaryClient ||
                  packet.mSenderSubId != SubClientId::PrimaryClient) {
                break;
              }
              using Status = packet_adapters::P2168AttributeLayerStatus;
              const auto status = packet_adapters::ConvertP2225AttributeLayerToP2168(
                  nativeBody(), target);
              success = status == Status::kConverted ||
                        status == Status::kConvertedWithOmissions;
              omitted = status == Status::kOmitted;
              break;
            }
            case MinecraftPacketIds::BossEvent: {
              if (recipientSubId != SubClientId::PrimaryClient ||
                  packet.mSenderSubId != SubClientId::PrimaryClient) {
                break;
              }
              const auto status = packet_adapters::ConvertP2225BossEventToP2168(
                  nativeBody(), target);
              success = status == packet_adapters::P2168BossEventStatus::kConverted;
              omitted = status == packet_adapters::P2168BossEventStatus::kOmittedRequest;
              break;
            }
            case MinecraftPacketIds::LegacyTelemetryEvent: {
              if (recipientSubId != SubClientId::PrimaryClient ||
                  packet.mSenderSubId != SubClientId::PrimaryClient) return;
              const auto status = packet_adapters::ConvertP2225LegacyTelemetryToP2168(
                  nativeBody(), selected.item_binding.get(), target);
              success = status == packet_adapters::P2168TelemetryStatus::Converted;
              // BDS has already applied the kill. Only the optional client
              // telemetry notification depends on this projection.
              if (!success) {
                plugin.ObserveP2168Telemetry(selected, status);
                return;
              }
              break;
            }
            case MinecraftPacketIds::UpdateEquip:
              success = recipientSubId == SubClientId::PrimaryClient &&
                        packet.mSenderSubId == SubClientId::PrimaryClient &&
                        selected.item_binding &&
                        packet_adapters::ValidateP2168UpdateEquip(nativeBody());
              if (success) target = nativeBody();
              break;
            case MinecraftPacketIds::LevelEvent: {
              if (static_cast<unsigned>(recipientSubId) != 0 ||
                  static_cast<unsigned>(packet.mSenderSubId) != 0) {
                break;
              }
              using Status = packet_adapters::P2168LevelEventStatus;
              const auto event_status = packet_adapters::ConvertP2225LevelEventToP2168(nativeBody(), target);
              success = event_status == Status::kValidated;
              // A valid presentation effect may have no verified 2168 mapping.
              omitted = event_status == Status::kOmitted || event_status == Status::kUnsupported;
              if (!success && event_status != Status::kOmitted) {
                plugin.ObserveP2168FilteredLevelEvent(selected, event_status, nativeBody());
              }
              break;
            }
            case MinecraftPacketIds::LevelEventGeneric:
              if (recipientSubId == SubClientId::PrimaryClient && packet.mSenderSubId == SubClientId::PrimaryClient) {
                using Status = packet_adapters::P2168LevelEventStatus;
                const auto status = packet_adapters::InspectP2168LevelEventGeneric(nativeBody());
                success = status == Status::kValidated;
                omitted = status == Status::kUnsupported;
                if (success) target = nativeBody();
              }
              break;
            case MinecraftPacketIds::CameraSpline:
              success =
                  static_cast<unsigned>(recipientSubId) == 0 &&
                  static_cast<unsigned>(packet.mSenderSubId) == 0 &&
                  packet_adapters::InspectP2168EmptyCameraSpline(
                      nativeBody()) ==
                      packet_adapters::P2168OptionalBootstrapStatus::kValidated;
              if (success) target = nativeBody();
              break;
            case MinecraftPacketIds::AvailableCommands:
              success =
                  packet_adapters::ConvertP2225AvailableCommandsToP2168(
                      nativeBody(), target) ==
                  packet_adapters::AvailableCommandsConversionStatus::Converted;
              break;
            case MinecraftPacketIds::ResourcePacksInfo:
              success =
                  packet_adapters::ConvertP2225ResourcePacksInfoToP2168(
                      nativeBody(), target) ==
                  packet_adapters::ResourcePackConversionStatus::Converted;
              break;
            case MinecraftPacketIds::ResourcePackStack:
              success =
                  packet_adapters::ConvertP2225ResourcePackStackToP2168(
                      nativeBody(), target) ==
                  packet_adapters::ResourcePackConversionStatus::Converted;
              break;
            case MinecraftPacketIds::ResourcePackDataInfo:
              success =
                  packet_adapters::ConvertP2225ResourcePackDataInfoToP2168(
                      nativeBody(), target) ==
                  packet_adapters::ResourcePackConversionStatus::Converted;
              break;
            case MinecraftPacketIds::ResourcePackChunkData:
              success =
                  packet_adapters::ConvertP2225ResourcePackChunkDataToP2168(
                      nativeBody(), target) ==
                  packet_adapters::ResourcePackConversionStatus::Converted;
              break;
            case MinecraftPacketIds::PlayerList:
              success = packet_adapters::ConvertP2225PlayerListToP2168(
                            nativeBody(), target) ==
                        packet_adapters::PlayerListConversionStatus::Converted;
              break;
            case MinecraftPacketIds::PlayerSkin:
              success = static_cast<unsigned>(recipientSubId) == 0 &&
                        static_cast<unsigned>(packet.mSenderSubId) == 0 &&
                        packet_adapters::ConvertP2225PlayerSkinToP2168(
                            nativeBody(), target) ==
                            packet_adapters::P2168PlayerSkinStatus::kConverted;
              break;
            case MinecraftPacketIds::BlockActorData:
              success = static_cast<unsigned>(recipientSubId) == 0 &&
                        static_cast<unsigned>(packet.mSenderSubId) == 0 &&
                        packet_adapters::ValidateP2168BlockActorData(nativeBody());
              if (success) target = nativeBody();
              break;
            case MinecraftPacketIds::PositionTrackingDBServerBroadcast:
              success =
                  recipientSubId == SubClientId::PrimaryClient &&
                  packet.mSenderSubId == SubClientId::PrimaryClient &&
                  packet_adapters::ValidateP2168PositionTrackingBroadcast(
                      nativeBody());
              if (success) target = nativeBody();
              break;
            case MinecraftPacketIds::UpdateTrade:
              success =
                  recipientSubId == SubClientId::PrimaryClient &&
                  packet.mSenderSubId == SubClientId::PrimaryClient &&
                  selected.item_binding &&
                  packet_adapters::ConvertP2225UpdateTradeToP2168(
                      nativeBody(), *selected.item_binding, target) ==
                      packet_adapters::P2168UpdateTradeStatus::kConverted;
              break;
            case MinecraftPacketIds::LevelSoundEvent: {
              if (static_cast<unsigned>(recipientSubId) != 0 ||
                  static_cast<unsigned>(packet.mSenderSubId) != 0) {
                break;
              }
              const auto sound_status =
                  packet_adapters::ConvertP2225LevelSoundEventToP2168(
                      nativeBody(), target);
              success = sound_status ==
                        packet_adapters::SoundConversionStatus::Converted;
              omitted = sound_status == packet_adapters::SoundConversionStatus::Omitted ||
                        sound_status == packet_adapters::SoundConversionStatus::Unsupported;
              break;
            }
            case MinecraftPacketIds::PlaySound:
              success = packet_adapters::ConvertP2225PlaySoundToP2168(
                            nativeBody(), target) ==
                        packet_adapters::SoundConversionStatus::Converted;
              break;
            case MinecraftPacketIds::ClientboundUpdateSoundData:
              success = packet_adapters::ConvertP2225SoundUpdateToP2168(
                            nativeBody(), target) ==
                        packet_adapters::SoundConversionStatus::Converted;
              break;
            case MinecraftPacketIds::RecordStarted:
              omitted = packet_adapters::ValidateP2225RecordStartedForP2168(
                            nativeBody()) ==
                        packet_adapters::SoundConversionStatus::Omitted;
              break;
            case MinecraftPacketIds::MapData: {
              if (recipientSubId != SubClientId::PrimaryClient ||
                  packet.mSenderSubId != SubClientId::PrimaryClient) {
                break;
              }
              const auto status = packet_adapters::ConvertP2225MapToP2168(
                  nativeBody(), target);
              success = status == packet_adapters::P2168MapStatus::kConverted ||
                        status == packet_adapters::P2168MapStatus::kProjectedMarkers;
              break;
            }
            case MinecraftPacketIds::PlayerEquipment:
              success = selected.item_binding &&
                        packet_adapters::P2225MobEquipmentToP2168(
                            nativeBody(), target, *selected.item_binding) ==
                            packet_adapters::P2168InventoryStatus::Converted;
              break;
            case MinecraftPacketIds::MobArmorEquipment:
              success = selected.item_binding &&
                        packet_adapters::P2225MobArmourEquipmentToP2168(
                            nativeBody(), target, *selected.item_binding) ==
                            packet_adapters::P2168InventoryStatus::Converted;
              break;
            case MinecraftPacketIds::InventoryContent:
            case MinecraftPacketIds::InventoryTransaction:
            case MinecraftPacketIds::InventorySlot: {
              using Status = packet_adapters::P2168InventoryStatus;
              if (selected.item_binding) {
                success = ConvertP2168BoundInventory(id, nativeBody(), target, *selected.item_binding) == Status::Converted;
                break;
              }
              if (recipientSubId != SubClientId::PrimaryClient || packet.mSenderSubId != SubClientId::PrimaryClient ||
                  nativeBody().empty() || nativeBody().size() > packet_adapters::kP2168InventoryBodyBudget) break;
              auto status = Status::Unsupported;
              if (id == MinecraftPacketIds::InventoryTransaction) {
                packet_adapters::P2168BootstrapTransactionShape shape;
                status = packet_adapters::P2225BootstrapInventoryTransactionToP2168(nativeBody(), target, shape);
              } else if (id == MinecraftPacketIds::InventorySlot) {
                status = packet_adapters::P2225EmptyInventorySlotToP2168(nativeBody(), target);
              }
              auto saved = std::make_unique<packet_adapters::P1001BodyPacket>(packet, std::move(nativeBody()));
              std::shared_ptr<const packet_adapters::P2168ItemBinding> binding;
              const auto delivery = plugin.RouteP2168EarlyInventory(source, selected, status, saved, binding);
              if (delivery == P2168InventoryDelivery::kDeferred) return;
              if (delivery == P2168InventoryDelivery::kRejected) break;
              if (binding) status = ConvertP2168BoundInventory(id, saved->body(), target, *binding);
              success = status == Status::Converted;
              break;
            }
            case MinecraftPacketIds::ItemStackResponse:
              success = selected.item_binding &&
                        packet_adapters::P2225ItemStackResponseToP2168(
                            nativeBody(), target) ==
                            packet_adapters::P2168InventoryStatus::Converted;
              break;
            case MinecraftPacketIds::CreativeContent:
              success = selected.item_binding &&
                        packet_adapters::ConvertP2225CreativeContentToP2168(
                            nativeBody(), *selected.item_binding, target) ==
                            packet_adapters::P2225InventoryConversionStatus::
                                Converted;
              break;
            case MinecraftPacketIds::CraftingData: {
              if (!selected.item_binding ||
                  recipientSubId != SubClientId::PrimaryClient ||
                  packet.mSenderSubId != SubClientId::PrimaryClient) {
                break;
              }
              auto catalog = selected.recipe_catalog
                                 ? std::make_shared<packet_adapters::P2168RecipeCatalog>(
                                       *selected.recipe_catalog)
                                 : std::make_shared<packet_adapters::P2168RecipeCatalog>();
              success = packet_adapters::ConvertP2225CraftingDataToP2168(
                            nativeBody(), *selected.item_binding, target,
                            nullptr, catalog.get()) ==
                        packet_adapters::P2225InventoryConversionStatus::Converted;
              if (success) next_catalog = std::move(catalog);
              break;
            }
            case MinecraftPacketIds::UnlockedRecipes:
              success = selected.recipe_catalog &&
                        recipientSubId == SubClientId::PrimaryClient &&
                        packet.mSenderSubId == SubClientId::PrimaryClient &&
                        packet_adapters::ConvertP2225RecipeUnlocksToP2168(
                            nativeBody(), *selected.recipe_catalog, target) ==
                            packet_adapters::P2225InventoryConversionStatus::Converted;
              break;
            case MinecraftPacketIds::AddPlayer:
              success = selected.item_binding &&
                        packet_adapters::ConvertP2225AddPlayerToP2168(
                            nativeBody(), target, *selected.item_binding) ==
                            packet_adapters::P2225ActorDataConversionStatus::
                                Converted;
              break;
            case MinecraftPacketIds::AddActor:
              success =
                  packet_adapters::ConvertP2225AddActorToP2168(nativeBody(),
                                                               target) ==
                  packet_adapters::P2225ActorDataConversionStatus::Converted;
              break;
            case MinecraftPacketIds::AddItemActor:
              success = selected.item_binding &&
                        packet_adapters::ConvertP2225AddItemActorToP2168(
                            nativeBody(), target, *selected.item_binding) ==
                            packet_adapters::P2225ActorDataConversionStatus::
                                Converted;
              break;
            case MinecraftPacketIds::SetActorData:
              success =
                  packet_adapters::ConvertP2225ActorDataToP2168(nativeBody(),
                                                                target) ==
                  packet_adapters::P2225ActorDataConversionStatus::Converted;
              break;
            case MinecraftPacketIds::Animate:
              success = packet_adapters::ConvertP2225AnimateToP2168(
                            nativeBody(), target) ==
                        packet_adapters::AnimateConversionStatus::Converted;
              break;
            case MinecraftPacketIds::UpdateAbilitiesPacket:
              success =
                  packet_adapters::ConvertP2225UpdateAbilitiesToP2168(
                      nativeBody(), target) ==
                  packet_adapters::P2225ActorDataConversionStatus::Converted;
              break;
            case MinecraftPacketIds::StartGame: {
              packet_adapters::P2225StartGameSourceMetadata metadata;
              success = packet_adapters::ConvertP2225StartGameToP2168Vanilla(
                            nativeBody(), target, metadata, Sha256Lowercase) ==
                        packet_adapters::StartGameConversionStatus::Converted;
              if (success) {
                auto const& native =
                    static_cast<StartGamePacket const&>(packet);
                // Compare the parsed source fields with the actual native
                // packet, never the rewritten checksum.
                success =
                    metadata.checksum ==
                        static_cast<std::uint64_t>(
                            native.mServerBlockTypeRegistryChecksum) &&
                    metadata.block_properties ==
                        native.mBlockProperties.get().size() &&
                    metadata.hashes ==
                        static_cast<bool>(native.mBlockNetworkIdsAreHashes) &&
                    metadata.client_generation ==
                        static_cast<bool>(
                            native.mServerEnabledClientSideGeneration);
                if (success) {
                  std::size_t offset = 0;
                  auto entityId =
                      packet_adapters::wire::readVarUInt<std::uint64_t>(target,
                                                                        offset);
                  auto runtime =
                      packet_adapters::wire::readVarUInt<std::uint64_t>(target,
                                                                        offset);
                  success = entityId && runtime &&
                            *runtime == native.mRuntimeId.get().rawID;
                  if (success) {
                    forwardedRuntimeId = *runtime;
                    forwardedUniqueId = native.mEntityId.get().rawID;
                  }
                }
              }
              break;
            }
            case MinecraftPacketIds::FullChunkData:
              success = packet_adapters::ConvertP2225LevelChunkToP2168(
                            nativeBody(), target) ==
                        packet_adapters::P2225ChunkConversionStatus::Converted;
              break;
            case MinecraftPacketIds::SubChunkPacket:
              success = packet_adapters::ConvertP2225SubChunkToP2168(
                            nativeBody(), target) ==
                        packet_adapters::P2225ChunkConversionStatus::Converted;
              break;
            case MinecraftPacketIds::UpdateBlock:
            case MinecraftPacketIds::UpdateBlockSynced:
            case MinecraftPacketIds::UpdateSubChunkBlocks:
              success =
                  packet_adapters::ConvertP2225BlockUpdateToP2168(
                      static_cast<std::uint32_t>(id), nativeBody(), target) ==
                  packet_adapters::P2225ChunkConversionStatus::Converted;
              break;
            case MinecraftPacketIds::MovePlayer:
              success =
                  packet_adapters::ConvertP2225MovePlayerToP2168(nativeBody(),
                                                                 target) ==
                  packet_adapters::PlayerMovementConversionStatus::Converted;
              break;
            case MinecraftPacketIds::MoveDeltaActor:
              success =
                  packet_adapters::ConvertP2225MoveActorDeltaToP2168(
                      nativeBody(), target) ==
                  packet_adapters::PlayerMovementConversionStatus::Converted;
              break;
            case MinecraftPacketIds::DimensionDataPacket:
              success = packet_adapters::convertP2225DimensionDataToP2168(
                            nativeBody(), target) ==
                        packet_adapters::DimensionData2168Status::Converted;
              break;
            case MinecraftPacketIds::CameraPresets:
              // Native target-10 fixtures establish the shared 2168/1001
              // camera format.
              success = packet_adapters::convertP2225CameraPresetsToP1001(
                            nativeBody(), target) ==
                        packet_adapters::CameraPresetsStatus::Converted;
              break;
            default:
              if (recipientSubId == SubClientId::PrimaryClient && packet.mSenderSubId == SubClientId::PrimaryClient &&
                  plugin.SkipP2168UnadaptedEgress(selected, id)) return;
              break;
          }
          if (omitted) {
            if (!plugin.IsLatestConnectionCurrent(source, selected)) {
              plugin.rejectLatestStartGame(source, recipientSubId, selected);
            }
            return;
          }
          if (success) {
            converted.emplace(packet, std::move(target));
          }
        }
        if (converted && !plugin.IsLatestConnectionCurrent(source, selected)) {
          converted.reset();
        }
        if (!converted) {
          plugin.getSelf().getLogger().warn("MagicStar p2168_join stage=outbound_rejected sequence={} packet_id={}",
                                            selected.sequence, static_cast<int>(id));
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        const bool recipe_send = id == MinecraftPacketIds::CraftingData ||
                                 id == MinecraftPacketIds::UnlockedRecipes;
        if (recipe_send && !plugin.BeginP2168RecipeSend(source, selected)) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        if (id == MinecraftPacketIds::StartGame &&
            (!forwardedUniqueId ||
             !plugin.IsP2168StartGamePlayerCurrent(
                 source, selected, forwardedRuntimeId, *forwardedUniqueId))) {
          plugin.rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        origin(source, *converted, recipientSubId);
        if (id == MinecraftPacketIds::LegacyTelemetryEvent) {
          plugin.ObserveP2168Telemetry(selected, packet_adapters::P2168TelemetryStatus::Converted);
        }
        if (recipe_send) {
          plugin.FinishP2168RecipeSend(source, selected, std::move(next_catalog));
        }
        if (id == MinecraftPacketIds::StartGame) {
          plugin.markLatestStartGameForwarded(
              source, selected, forwardedRuntimeId, recipientSubId, forwardedUniqueId);
        }
      } catch (...) {
        plugin.rejectLatestStartGame(source, recipientSubId, selected);
      }
      return;
    }
    if (selected.protocol != 1001) { plugin.rejectLatestStartGame(source, recipientSubId, selected); return; }
    if (id == MinecraftPacketIds::PlayerList) {
        std::vector<packet_adapters::P1001BodyPacket> groups;
        bool prepared = false;
        try {
            if (disposition == LatestStartGameDisposition::Convert) {
                BinaryStream stream;
                packet.write(stream);
                std::vector<std::string> bodies;
                auto status = packet_adapters::convertP2225PlayerListToP1001(stream.mBuffer, bodies);
                if (status == packet_adapters::PlayerListConversionStatus::Converted) {
                    groups.reserve(bodies.size());
                    for (auto& body : bodies) { groups.emplace_back(packet, std::move(body)); }
                    prepared = true;
                } else {
                    plugin.getSelf().getLogger().warn(
                        "MagicStar latest_player_list stage=conversion_rejected status={} bytes={}",
                        static_cast<int>(status), stream.mBuffer.size());
                }
            }
        } catch (...) { prepared = false; }
        if (!prepared) { plugin.rejectLatestStartGame(source, recipientSubId, selected); return; }
        for (auto const& group : groups) {
            bool current = false;
            try {
                current = plugin.IsLatestConnectionCurrent(source, selected);
            } catch (...) {}
            if (!current) { plugin.rejectLatestStartGame(source, recipientSubId, selected); return; }
            origin(source, group, recipientSubId);
        }
        return;
    }
    if (id == MinecraftPacketIds::ClientCacheMissResponsePacket) {
        plugin.getSelf().getLogger().warn("MagicStar latest_chunks stage=conversion_rejected packet_id=136 status={}",
            static_cast<int>(packet_adapters::P2225ChunkConversionStatus::Unsupported));
        plugin.rejectLatestStartGame(source, recipientSubId, selected);
        return;
    }
    try {
        if (disposition == LatestStartGameDisposition::Convert) {
            BinaryStream stream;
            packet.write(stream);
            std::string target;
            bool success = false;
            int status = 0;
            if (id == MinecraftPacketIds::StartGame) {
                packet_adapters::P2225StartGameRegistryFields registry;
                auto conversion = packet_adapters::convertP2225StartGameToP1001(stream.mBuffer, target, registry);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::StartGameConversionStatus::Converted;
                if (success) {
                    auto const& native = static_cast<StartGamePacket const&>(packet);
                    success = registry.checksum == static_cast<std::uint64_t>(native.mServerBlockTypeRegistryChecksum)
                        && registry.blockProperties == native.mBlockProperties.get().size()
                        && registry.hashes == static_cast<bool>(native.mBlockNetworkIdsAreHashes);
                    if (success) {
                        std::size_t runtimeOffset = 0;
                        auto entityId = packet_adapters::wire::readVarUInt<std::uint64_t>(target, runtimeOffset);
                        auto runtime = packet_adapters::wire::readVarUInt<std::uint64_t>(target, runtimeOffset);
                        if (entityId && runtime && *runtime == native.mRuntimeId.get().rawID) {
                            forwardedRuntimeId = *runtime;
                        }
                    }
                    if (success) {
                        plugin.observeLatestBlockDefinitions(source, selected, native);
                        plugin.getSelf().getLogger().info(
                            "MagicStar latest_block_registry stage=start_game_fields_verified checksum={} block_properties={} hashes={}",
                            registry.checksum, registry.blockProperties, registry.hashes);
                    } else { status = static_cast<int>(packet_adapters::StartGameConversionStatus::InvalidCanonicalBody); }
                }
            } else if (id == MinecraftPacketIds::UpdateBlock || id == MinecraftPacketIds::UpdateBlockSynced
                       || id == MinecraftPacketIds::UpdateSubChunkBlocks) {
                auto conversion = packet_adapters::convertP2225BlockUpdateToP1001(
                    static_cast<std::uint32_t>(id), stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225ChunkConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::CameraPresets) {
                auto conversion = packet_adapters::convertP2225CameraPresetsToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::CameraPresetsStatus::Converted;
            } else if (id == MinecraftPacketIds::AddActor) {
                auto conversion = packet_adapters::convertP2225AddActorToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225ActorDataConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::AddItemActor) {
                auto conversion = packet_adapters::convertP2225AddItemActorToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225ActorDataConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::SetActorData) {
                auto conversion = packet_adapters::convertP2225ActorDataToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225ActorDataConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::CraftingData) {
                packet_adapters::P2225CraftingDataDiagnostics diagnostics;
                auto conversion = packet_adapters::convertP2225CraftingDataToP1001(stream.mBuffer, target, &diagnostics);
                plugin.getSelf().getLogger().info(
                    "MagicStar latest_crafting stage=conversion status={} source={} retained={} absent_unlock={} unavailable={}",
                    static_cast<int>(conversion), diagnostics.sourceRecipeCount, diagnostics.retainedRecipeCount,
                    diagnostics.filteredAbsentUnlockCount, diagnostics.filteredUnavailableCount);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225InventoryConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::CreativeContent) {
                packet_adapters::P2225CreativeContentDiagnostics diagnostics;
                auto conversion = packet_adapters::convertP2225CreativeContentToP1001(stream.mBuffer, target, &diagnostics);
                if (diagnostics.unavailableBlockCount != 0) {
                    plugin.getSelf().getLogger().warn(
                        "MagicStar latest_creative stage=unavailable_block count={} first_block_id={} first_item_id={} known_source={} filtered_entries={} filtered_icons={}",
                        diagnostics.unavailableBlockCount, diagnostics.firstUnavailableBlockRuntimeId,
                        diagnostics.firstUnavailableItemNetworkId, diagnostics.firstUnavailableBlockKnownSource,
                        diagnostics.filteredEntryCount, diagnostics.filteredGroupIconCount);
                }
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225InventoryConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::PlaySound || id == MinecraftPacketIds::ClientboundUpdateSoundData
                       || id == MinecraftPacketIds::RecordStarted) {
                auto conversion = id == MinecraftPacketIds::PlaySound
                    ? packet_adapters::convertP2225PlaySoundToP1001(stream.mBuffer, target)
                    : id == MinecraftPacketIds::ClientboundUpdateSoundData
                        ? packet_adapters::convertP2225SoundUpdateToP1001(stream.mBuffer, target)
                        : packet_adapters::validateP2225RecordStartedForP1001(stream.mBuffer);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::SoundConversionStatus::Converted;
                omitted = conversion == packet_adapters::SoundConversionStatus::Omitted;
            } else if (id == MinecraftPacketIds::Animate) {
                auto conversion = packet_adapters::convertP2225AnimateToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::AnimateConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::PlayerEquipment) {
                auto conversion = packet_adapters::convertP2225MobEquipmentToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225InventoryConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::InventoryTransaction) {
                auto conversion = packet_adapters::convertP2225InventoryTransactionToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225InventoryConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::MoveDeltaActor) {
                auto conversion = packet_adapters::convertP2225MoveActorDeltaToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::PlayerMovementConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::MovePlayer) {
                auto conversion = packet_adapters::convertP2225MovePlayerToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::PlayerMovementConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::ResourcePacksInfo) {
                auto conversion = packet_adapters::convertP2225ResourcePacksInfoToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::ResourcePackConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::FullChunkData || id == MinecraftPacketIds::SubChunkPacket) {
                std::uint32_t rejectionReasons = 0;
                packet_adapters::P2225ChunkDiagnostics diagnostics;
                auto conversion = id == MinecraftPacketIds::FullChunkData
                    ? packet_adapters::convertP2225LevelChunkToP1001(stream.mBuffer, target)
                    : packet_adapters::convertP2225SubChunkToP1001(stream.mBuffer, target, &rejectionReasons, &diagnostics);
                if (conversion != packet_adapters::P2225ChunkConversionStatus::Converted) {
                    auto const& rewrite = diagnostics.rewrite;
                    plugin.getSelf().getLogger().warn(
                        "MagicStar latest_chunks stage=projection_rejected reasons={} failure={} bytes={} entry={} entries={} payload_bytes={} layer={} bits={} palette_index={} palette_size={} source_id={} referenced_voxels={} failed_slots={} referenced_failed_slots={}",
                        rejectionReasons, static_cast<int>(diagnostics.failure), stream.mBuffer.size(),
                        diagnostics.entryIndex, diagnostics.entryCount, diagnostics.payloadBytes, rewrite.layerIndex,
                        rewrite.bitsPerBlock, rewrite.paletteIndex, rewrite.paletteSize, rewrite.sourceId,
                        rewrite.referencedVoxelCount, rewrite.failedSlots, rewrite.referencedFailedSlots);
                }
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225ChunkConversionStatus::Converted;
            } else if (id == MinecraftPacketIds::InventoryContent || id == MinecraftPacketIds::InventorySlot
                       || id == MinecraftPacketIds::ItemStackResponse) {
                auto conversion = id == MinecraftPacketIds::InventoryContent
                    ? packet_adapters::convertP2225InventoryContentToP1001(stream.mBuffer, target)
                    : id == MinecraftPacketIds::InventorySlot
                        ? packet_adapters::convertP2225InventorySlotToP1001(stream.mBuffer, target)
                        : packet_adapters::convertP2225ItemStackResponseToP1001(stream.mBuffer, target);
                status = static_cast<int>(conversion);
                success = conversion == packet_adapters::P2225InventoryConversionStatus::Converted;
            } else {
                success = packet_adapters::validateP2225ResourcePackStack(stream.mBuffer);
                status = success ? 0 : 1;
                if (success) { target = std::move(stream.mBuffer); }
            }
            if (success) {
                converted.emplace(packet, std::move(target));
            } else if (!omitted) {
                if (id == MinecraftPacketIds::MovePlayer) {
                    plugin.getSelf().getLogger().warn("MagicStar latest_move_player stage=format_rejected phase=s2c status={} bytes={}",
                        status, stream.mBuffer.size());
                } else {
                    plugin.getSelf().getLogger().warn("MagicStar latest_start_game stage=conversion_rejected packet_id={} status={} bytes={}",
                        static_cast<int>(id), status, stream.mBuffer.size());
                }
            }
        }
        if ((converted || omitted) && !plugin.IsLatestConnectionCurrent(source, selected)) {
            converted.reset();
            omitted = false;
        }
    } catch (...) { converted.reset(); omitted = false; }
    if (omitted) { return; }
    if (!converted) { plugin.rejectLatestStartGame(source, recipientSubId, selected); return; }
    origin(source, *converted, recipientSubId);
    if (id == MinecraftPacketIds::StartGame) {
        plugin.markLatestStartGameForwarded(source, selected, forwardedRuntimeId, recipientSubId);
    }
    if (id == MinecraftPacketIds::StartGame || id == MinecraftPacketIds::ResourcePacksInfo
        || id == MinecraftPacketIds::ResourcePackStack) {
        plugin.getSelf().getLogger().info("MagicStar latest_start_game stage=forwarded packet_id={}", static_cast<int>(id));
    }
}

struct LatestStartGameSendHook : public NetworkSystem {
private:
    using NativeSend = decltype(&NetworkSystem::send);
    inline static ll::memory::FuncPtr target_{};
    inline static NativeSend original_send_{};

public:
    static int hook(bool suspendThreads = true) {
        if (!target_) { target_ = ll::memory::resolveIdentifier<NativeSend>(&NetworkSystem::send); }
        return ll::memory::hookEx(
            target_,
            ll::memory::toFuncPtr(&LatestStartGameSendHook::detour),
            reinterpret_cast<ll::memory::FuncPtr*>(&original_send_),
            ll::memory::HookPriority::Normal,
            ll::memory::RegisterSaveOptions::SaveNone,
            suspendThreads
        );
    }

    static bool unhook(bool suspendThreads = true) {
        return ll::memory::unhook(target_, ll::memory::toFuncPtr(&LatestStartGameSendHook::detour), suspendThreads);
    }

    static void SendOriginal(
        NetworkSystem& network, NetworkIdentifier const& source, Packet const& packet, SubClientId recipientSubId
    ) {
        (network.*original_send_)(source, packet, recipientSubId);
    }

    void detour(NetworkIdentifier const& source, Packet const& packet, SubClientId recipientSubId) {
        auto& plugin = MagicStar::getInstance();
        LatestConnectionSelection selected;
        try { selected = plugin.SelectLatestConnection(source); } catch (...) { return; }
        DispatchLatestSend(plugin, source, packet, recipientSubId, selected,
            [this](NetworkIdentifier const& target, Packet const& outgoing, SubClientId subId) {
                SendOriginal(*this, target, outgoing, subId);
            });
    }
};

LL_TYPE_INSTANCE_HOOK(
    LatestRosterBroadcastHook,
    ll::memory::HookPriority::Normal,
    LoopbackPacketSender,
    &LoopbackPacketSender::$sendToClients,
    void,
    std::vector<NetworkIdentifierWithSubId> const& recipients,
    Packet const& packet
) {
    auto& plugin = MagicStar::getInstance();
    auto id = packet.getId();
    bool legacyCovered = id == MinecraftPacketIds::PlayerList ||
                         id == MinecraftPacketIds::SetActorData ||
                         id == MinecraftPacketIds::AddActor ||
                         id == MinecraftPacketIds::MoveDeltaActor ||
                         id == MinecraftPacketIds::PlayerEquipment ||
                         id == MinecraftPacketIds::Animate ||
                         id == MinecraftPacketIds::PlaySound ||
                         id == MinecraftPacketIds::ClientboundUpdateSoundData ||
                         id == MinecraftPacketIds::RecordStarted ||
                         id == MinecraftPacketIds::NetworkSettings;
    struct Target {
        std::unique_ptr<NetworkIdentifier> id;
        SubClientId subId;
        LatestConnectionSelection selection;
    };
    std::vector<Target> targets;
    // A recipient can bind a 2193 route while a mixed broadcast is collected.
    // Use the captured generation at the final native send in this mode.
    bool split = plugin.IsLatestLoginProtocolReady(2193);
    try {
        targets.reserve(recipients.size());
        for (auto const& recipient : recipients) {
            auto snapshot = snapshotOutboundIdentifier(recipient.id);
            if (!snapshot) { return; }
            auto selection = plugin.SelectLatestConnection(*snapshot);
            if (selection.disposition != LatestStartGameDisposition::PassOriginal
                && (selection.protocol != 1001 || legacyCovered
                    || selection.disposition != LatestStartGameDisposition::Convert)) { split = true; }
            targets.push_back({std::move(snapshot), recipient.subClientId, std::move(selection)});
        }
    } catch (...) { return; }
    if (!split) { origin(recipients, packet); return; }
    auto& network = std::visit(
        [](auto const& reference) -> NetworkSystem& { return reference.get(); },
        static_cast<ClientOrServerNetworkSystemRef::BaseT&>(mNetwork.get())
    );
    for (auto const& target : targets) {
        // Never reuse a converted body across protocols or a rebound recipient.
        if (plugin.IsLatestConnectionCurrent(*target.id, target.selection)) {
            DispatchLatestSend(plugin, *target.id, packet, target.subId, target.selection,
                [&network](NetworkIdentifier const& source, Packet const& outgoing, SubClientId subId) {
                    LatestStartGameSendHook::SendOriginal(network, source, outgoing, subId);
                });
        }
    }
}

LL_TYPE_INSTANCE_HOOK(
    LatestLoginHook,
    ll::memory::HookPriority::High,
    ServerNetworkHandler,
    &ServerNetworkHandler::$handle,
    void,
    NetworkIdentifier const& source,
    std::shared_ptr<LoginPacket> packet
) {
  auto& plugin = MagicStar::getInstance();
  LatestConnectionSelection captured;
  if (plugin.processLatestLogin(source, packet, captured)) {
    if (captured.peer &&
        !plugin.IsLatestLoginCurrent(captured, LatestLoginState::Forwarded)) {
      plugin.RejectLatestIngressSelection(captured);
      return;
    }
    try {
      origin(source, std::move(packet));
    } catch (...) {
      if (!captured.peer) {
        throw;
      }
      plugin.RejectLatestIngressSelection(captured);
    }
  }
}
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
LL_TYPE_INSTANCE_HOOK(
    LoginHook,
    ll::memory::HookPriority::High,
    ServerNetworkHandler,
    &ServerNetworkHandler::$handle,
    void,
    NetworkIdentifier const& source,
    std::shared_ptr<LoginPacket> packet
) {
    if (MagicStar::getInstance().processLogin(source, packet)) {
        origin(source, std::move(packet));
    }
}

LL_TYPE_INSTANCE_HOOK(
    StageProbeInboundHook,
    ll::memory::HookPriority::High,
    ServerNetworkHandler,
    &ServerNetworkHandler::$handle,
    void,
    NetworkIdentifier const& source,
    ClientToServerHandshakePacket const& packet
) {
    MagicStar::getInstance().recordStageDiagnostic(
        StageDiagnosticStage::ClientToServerHandshakeHandleUncorrelated
    );
    MagicStar::getInstance().recordStage("client_to_server_handshake_handle", source);
    origin(source, packet);
}

LL_TYPE_INSTANCE_HOOK(
    StageProbeSendHook,
    ll::memory::HookPriority::High,
    NetworkSystem,
    &NetworkSystem::send,
    void,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId
) {
    auto id = packet.getId();
    if (id == MinecraftPacketIds::ServerToClientHandshake) {
        MagicStar::getInstance().recordStageDiagnostic(
            StageDiagnosticStage::ServerToClientHandshakeSendCallUncorrelated
        );
        MagicStar::getInstance().recordStage("server_to_client_handshake_send_call", source);
    }
    origin(source, packet, recipientSubId);
}

LL_TYPE_INSTANCE_HOOK(
    P1001OutboundSendHook,
    ll::memory::HookPriority::Normal,
    NetworkSystem,
    &NetworkSystem::send,
    void,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId
) {
    auto& plugin = MagicStar::getInstance();
    auto id = packet.getId();
    if (id == MinecraftPacketIds::Respawn) { plugin.observeRespawnReady(source, packet, recipientSubId); }
    if (!plugin.shouldAdaptOutbound(id)) {
        origin(source, packet, recipientSubId);
        return;
    }
    auto disposition = plugin.outboundDisposition(source);
    if (disposition == P1001OutboundDisposition::PassOriginal) {
        origin(source, packet, recipientSubId);
        return;
    }
    if (disposition == P1001OutboundDisposition::Reject) {
        plugin.rejectP1001Outbound(source, recipientSubId);
        return;
    }
    if (id == MinecraftPacketIds::ClientCacheMissResponsePacket) {
        plugin.getSelf().getLogger().warn("MagicStar p1001 chunks status=cached_response_rejected");
        plugin.rejectP1001Outbound(source, recipientSubId);
        return;
    }

    std::optional<packet_adapters::P1001BodyPacket> converted;
    int reason = -1;
    try {
        BinaryStream canonicalStream;
        packet.write(canonicalStream);
        std::string convertedBody;
        bool success = false;
        if (id == MinecraftPacketIds::StartGame) {
            auto status = packet_adapters::convertP975StartGameToP1001(canonicalStream.mBuffer, convertedBody);
            reason = static_cast<int>(status);
            success = status == packet_adapters::StartGameConversionStatus::Converted;
        } else if (id == MinecraftPacketIds::FullChunkData || id == MinecraftPacketIds::SubChunkPacket) {
            auto status = id == MinecraftPacketIds::FullChunkData
                ? packet_adapters::validateUncachedLevelChunkBody(canonicalStream.mBuffer)
                : packet_adapters::validateUncachedSubChunkBody(canonicalStream.mBuffer);
            reason = static_cast<int>(status);
            success = status == packet_adapters::P1001ChunkDeliveryStatus::Uncached;
            if (success) { convertedBody = std::move(canonicalStream.mBuffer); }
        } else if (id == MinecraftPacketIds::InventorySlot) {
            success = packet_adapters::P1001InventorySlotView::read(canonicalStream.mBuffer).has_value();
            reason = success ? 0 : 1;
            if (success) { convertedBody = std::move(canonicalStream.mBuffer); }
        } else if (id == MinecraftPacketIds::ClientboundAttributeLayerSyncPacket) {
            auto status = packet_adapters::convertP975AttributeLayerBodyToP1001(canonicalStream.mBuffer, convertedBody);
            reason = static_cast<int>(status);
            success = status == packet_adapters::P1001AttributeLayerStatus::Converted;
        } else if (id == MinecraftPacketIds::GraphicsParameterOverridePacket) {
            auto status = packet_adapters::convertP975GraphicsBodyToP1001(canonicalStream.mBuffer, convertedBody);
            reason = static_cast<int>(status);
            success = status == packet_adapters::P1001GraphicsStatus::Converted;
        } else if (id == MinecraftPacketIds::BossEvent) {
            auto status = packet_adapters::convertP975BossBodyToP1001(canonicalStream.mBuffer, convertedBody);
            reason = static_cast<int>(status);
            success = status == packet_adapters::P1001BossStatus::Converted;
        } else if (id == MinecraftPacketIds::LevelSoundEvent) {
            std::size_t offset = 0;
            auto soundId = packet_adapters::wire::readVarUInt<std::uint32_t>(canonicalStream.mBuffer, offset);
            auto identity = soundId ? soundIdentityFromId(*soundId) : std::nullopt;
            auto status = identity
                ? packet_adapters::convertP975SoundBodyToP1001(canonicalStream.mBuffer, *identity, convertedBody)
                : packet_adapters::P1001SoundStatus::Unmapped;
            reason = static_cast<int>(status);
            success = status == packet_adapters::P1001SoundStatus::Converted;
        } else {
            auto kind = id == MinecraftPacketIds::InventoryContent
                ? packet_adapters::P1001InventoryPacket::InventoryContent
                : packet_adapters::P1001InventoryPacket::ArmorEquipment;
            auto status = packet_adapters::convertP975InventoryBodyToP1001(kind, canonicalStream.mBuffer, convertedBody);
            reason = static_cast<int>(status);
            success = status == packet_adapters::P1001InventoryStatus::Converted;
        }
        if (success) {
            if (id == MinecraftPacketIds::StartGame) {
                plugin.noteRespawnBinding(source, id, canonicalStream.mBuffer, recipientSubId);
            }
            converted.emplace(packet, std::move(convertedBody));
        }
    } catch (...) {
        // No partial body is sent when serialization or allocation fails.
        plugin.getSelf().getLogger().warn("MagicStar p1001 outbound status=conversion_exception");
    }
    if (!converted) {
        plugin.getSelf().getLogger().warn(
            "MagicStar p1001 outbound status=conversion_rejected packet={} reason={}", static_cast<int>(id), reason
        );
        plugin.rejectP1001Outbound(source, recipientSubId);
        return;
    }

    origin(source, *converted, recipientSubId);
    if (id != MinecraftPacketIds::FullChunkData && id != MinecraftPacketIds::SubChunkPacket
        && id != MinecraftPacketIds::InventorySlot && id != MinecraftPacketIds::ClientboundAttributeLayerSyncPacket) {
        plugin.getSelf().getLogger().info("MagicStar p1001 outbound status=forwarded packet={}", static_cast<int>(id));
    }
}

LL_TYPE_INSTANCE_HOOK(
    P1001BroadcastHook,
    ll::memory::HookPriority::Normal,
    NetworkSystem,
    &NetworkSystem::sendToMultiple,
    void,
    std::vector<NetworkIdentifierWithSubId> const& recipients,
    Packet const& packet
) {
    auto& plugin = MagicStar::getInstance();
    auto id = packet.getId();
    if (!plugin.shouldAdaptOutbound(id)) {
        origin(recipients, packet);
        return;
    }
    bool needsSplit = false;
    for (auto const& recipient : recipients) {
        if (plugin.outboundDisposition(recipient.id) != P1001OutboundDisposition::PassOriginal) {
            needsSplit = true;
            break;
        }
    }
    if (!needsSplit) {
        origin(recipients, packet);
        return;
    }
    struct OutboundRecipient {
        std::unique_ptr<NetworkIdentifier> id;
        SubClientId subClientId;
    };
    std::vector<OutboundRecipient> targets;
    try {
        // Sending/rejecting can reenter connection cleanup. Snapshot before per-client native calls.
        // Generated NetherNet copy members are unavailable; use supported native type constructors instead.
        targets.reserve(recipients.size());
        for (auto const& recipient : recipients) {
            auto id = snapshotOutboundIdentifier(recipient.id);
            if (!id) {
                plugin.getSelf().getLogger().warn("MagicStar p1001 outbound status=broadcast_snapshot_failed");
                return;
            }
            targets.push_back({std::move(id), recipient.subClientId});
        }
    } catch (...) {
        plugin.getSelf().getLogger().warn("MagicStar p1001 outbound status=broadcast_snapshot_failed");
        return;
    }
    for (auto const& recipient : targets) {
        send(*recipient.id, packet, recipient.subClientId);
    }
}

LL_TYPE_INSTANCE_HOOK(
    P1001InboundReceiveHook,
    ll::memory::HookPriority::Normal,
    NetworkConnection,
    &NetworkConnection::receivePacket,
    NetworkPeer::DataStatus,
    std::string& packetFrame,
    std::shared_ptr<std::chrono::steady_clock::time_point> const& timepoint
) {
    auto status = origin(packetFrame, timepoint);
    if (status != NetworkPeer::DataStatus::HasData) {
        return status;
    }
    try {
        if (MagicStar::getInstance().processP1001InboundFrame(mId.get(), packetFrame)) {
            return status;
        }
    } catch (...) {
        MagicStar::getInstance().getSelf().getLogger().warn(
            "MagicStar p1001 chunk_requests status=conversion_exception"
        );
    }
    packetFrame.clear();
    return NetworkPeer::DataStatus::BrokenData;
}

LL_TYPE_INSTANCE_HOOK(
    StageDiagnosticAuthHook,
    ll::memory::HookPriority::High,
    ServerNetworkHandler,
    &ServerNetworkHandler::$_onClientAsyncAuthorized,
    void,
    NetworkIdentifier const& source,
    ConnectionRequest const& request,
    PlayerAuthenticationInfo const& playerInfo,
    std::optional<MessToken> const& hostMessToken
) {
    MagicStar::getInstance().recordStageDiagnostic(
        StageDiagnosticStage::NativeAuthSuccessCallbackEntry
    );
    origin(source, request, playerInfo, hostMessToken);
}

LL_TYPE_INSTANCE_HOOK(
    StageDiagnosticValidationHook,
    ll::memory::HookPriority::High,
    ServerNetworkHandler,
    &ServerNetworkHandler::$_validateLoginPacket,
    std::optional<PlayerAuthenticationInfo>,
    NetworkIdentifier const& source,
    LoginPacket const& packet
) {
    MagicStar::getInstance().recordStageDiagnostic(
        StageDiagnosticStage::NativeLoginValidationEntry
    );
    return origin(source, packet);
}
#endif

LL_TYPE_INSTANCE_HOOK(
    ConnectionClosedHook,
    ll::memory::HookPriority::High,
    NetworkSystem,
    &NetworkSystem::$onConnectionClosed,
    void,
    NetworkIdentifier const&                    source,
    Connection::DisconnectFailReason const     reason,
    std::string const&                          messageFromServer,
    std::string const&                          messageBodyOverride,
    bool                                        skipDisconnectMessage,
    Json::Value const&                          sessionSummary
) {
    auto& plugin = MagicStar::getInstance();
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    const auto closing = plugin.SelectLatestConnection(source);
    const bool owned = closing.protocol == 2193 && closing.peer;
    struct FinishClose {
        MagicStar& plugin;
        LatestConnectionSelection const* selection;
        ~FinishClose() { if (selection) plugin.FinishP2193Close(*selection); }
    } finish{plugin, owned ? &closing : nullptr};
    if (owned) {
        // Native teardown may emit its last controls before it returns.
        plugin.RejectLatestIngressSelection(closing);
    } else if (closing.disposition != LatestStartGameDisposition::Reject || closing.peer) {
        plugin.onConnectionClosed(source);
    }
#else
    plugin.onConnectionClosed(source);
#endif
    origin(
        source,
        reason,
        messageFromServer,
        messageBodyOverride,
        skipDisconnectMessage,
        sessionSummary
    );
}

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
namespace {

bool loginCanaryEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_LOGIN_CANARY",
        value.data(),
        static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_LOGIN_CANARY");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool stageProbeEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_STAGE_PROBE", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_STAGE_PROBE");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool startGameAdapterEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_START_GAME_ADAPTER", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_START_GAME_ADAPTER");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool chunkRequestAdapterEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_CHUNK_REQUEST_ADAPTER", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_CHUNK_REQUEST_ADAPTER");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool inventoryAdapterEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_INVENTORY_ADAPTER", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_INVENTORY_ADAPTER");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool soundAdapterEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_SOUND_ADAPTER", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_SOUND_ADAPTER");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool transactionAdapterEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_TRANSACTION_ADAPTER", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_TRANSACTION_ADAPTER");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool playerAuthInputAdapterEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_PLAYER_AUTH_INPUT_ADAPTER", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_PLAYER_AUTH_INPUT_ADAPTER");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool movementProbeEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_MOVEMENT_PROBE", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_MOVEMENT_PROBE");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

bool stageDiagnosticEnvironmentEnabled() {
#    if defined(_WIN32)
    std::array<char, 9> value{};
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_STAGE_DIAGNOSTIC", value.data(), static_cast<DWORD>(value.size())
    );
    return length == 8 && std::string_view(value.data(), length) == "isolated";
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_STAGE_DIAGNOSTIC");
    return value != nullptr && std::string_view(value) == "isolated";
#    endif
}

StageDiagnosticFault stageDiagnosticFaultFromEnvironment() {
#    if defined(_WIN32)
    std::array<char, 36> value{};
    SetLastError(ERROR_SUCCESS);
    DWORD length = GetEnvironmentVariableA(
        "MAGICSTAR_P1001_STAGE_DIAGNOSTIC_FAULT",
        value.data(),
        static_cast<DWORD>(value.size())
    );
    if (length == 0) {
        return GetLastError() == ERROR_ENVVAR_NOT_FOUND ? StageDiagnosticFault::Unset
                                                       : StageDiagnosticFault::Invalid;
    }
    if (length >= value.size()) {
        return StageDiagnosticFault::Invalid;
    }
    std::string_view fault(value.data(), length);
#    else
    auto const* value = std::getenv("MAGICSTAR_P1001_STAGE_DIAGNOSTIC_FAULT");
    if (value == nullptr) {
        return StageDiagnosticFault::Unset;
    }
    std::string_view fault(value);
    if (fault.empty()) {
        return StageDiagnosticFault::Invalid;
    }
#    endif

    if (fault == "auth_hook_install_failure") {
        return StageDiagnosticFault::AuthHookInstallFailure;
    }
    if (fault == "validation_hook_install_failure") {
        return StageDiagnosticFault::ValidationHookInstallFailure;
    }
    if (fault == "player_connect_listener_unavailable") {
        return StageDiagnosticFault::PlayerConnectListenerUnavailable;
    }
    return StageDiagnosticFault::Invalid;
}

} // namespace

bool MagicStar::validateLoginCanaryAbi() {
    if (sizeof(LoginPacketPayload) != 16
        || offsetof(LoginPacketPayload, mClientNetworkVersion) != 0) {
        getSelf().getLogger().warn("MagicStar p1001 login canary stage=abi_rejected");
        return false;
    }
    try {
        auto native = MinecraftPackets::createPacket(MinecraftPacketIds::Login);
        if (!native || native->getId() != MinecraftPacketIds::Login) { return false; }
    } catch (...) { return false; }
    getSelf().getLogger().info("MagicStar p1001 login canary stage=native_login_factory_verified");
    return true;
}

P1001OutboundDisposition MagicStar::outboundDisposition(NetworkIdentifier const& source) {
    if (!mStartGameAdapterReady.load(std::memory_order_acquire)) {
        return P1001OutboundDisposition::PassOriginal;
    }
    auto identity = sessionIdentity(source);
    auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
    if (!route || route->protocol != kP1001Protocol) {
        return P1001OutboundDisposition::PassOriginal;
    }
    if (route->state != ProtocolRouteState::Routing) {
        return P1001OutboundDisposition::Reject;
    }
    return P1001OutboundDisposition::Convert;
}

bool MagicStar::shouldAdaptOutbound(MinecraftPacketIds id) const {
    return ((id == MinecraftPacketIds::StartGame || id == MinecraftPacketIds::BossEvent
             || id == MinecraftPacketIds::GraphicsParameterOverridePacket
             || id == MinecraftPacketIds::ClientboundAttributeLayerSyncPacket)
            && mStartGameAdapterReady.load(std::memory_order_acquire))
        || ((id == MinecraftPacketIds::FullChunkData || id == MinecraftPacketIds::SubChunkPacket
             || id == MinecraftPacketIds::ClientCacheMissResponsePacket)
            && mChunkRequestAdapterReady.load(std::memory_order_acquire))
        || ((id == MinecraftPacketIds::InventoryContent || id == MinecraftPacketIds::MobArmorEquipment
             || id == MinecraftPacketIds::InventorySlot)
            && mInventoryAdapterReady.load(std::memory_order_acquire))
        || (id == MinecraftPacketIds::LevelSoundEvent && mSoundAdapterReady.load(std::memory_order_acquire));
}

void MagicStar::verifyOutboundSnapshot(NetworkIdentifier const& source) {
    bool verified = false;
    {
        // Only one initial probe may decide readiness; a late failure must not revoke an admitted route's format.
        std::scoped_lock lock(mOutboundSnapshotMutex);
        if (!mLoginCanaryReady.load(std::memory_order_acquire)
            || !mStartGameAdapterReady.load(std::memory_order_acquire)
            || mOutboundSnapshotVerified.load(std::memory_order_acquire)) {
            return;
        }
        try {
            verified = static_cast<bool>(snapshotOutboundIdentifier(source));
        } catch (...) {}
        if (!mLoginCanaryReady.load(std::memory_order_acquire)
            || !mStartGameAdapterReady.load(std::memory_order_acquire)) {
            return;
        }
        if (verified) {
            mOutboundSnapshotVerified.store(true, std::memory_order_release);
        } else {
            mStartGameAdapterReady.store(false, std::memory_order_release);
            mInventoryAdapterReady.store(false, std::memory_order_release);
            mSoundAdapterReady.store(false, std::memory_order_release);
            mLoginCanaryReady.store(false, std::memory_order_release);
        }
    }
    if (verified) {
        getSelf().getLogger().info("MagicStar p1001 outbound status=recipient_snapshot_verified");
    } else {
        getSelf().getLogger().warn("MagicStar p1001 outbound status=recipient_snapshot_rejected");
    }
}

bool MagicStar::validateStartGameAdapterAbi() {
    try {
        // Native factory ownership avoids unavailable generated member destructors in the LL header.
        auto canonical = MinecraftPackets::createPacket(MinecraftPacketIds::StartGame);
        if (!canonical) {
            getSelf().getLogger().warn("MagicStar p1001 start_game status=native_contract_rejected");
            return false;
        }
        auto& startGame = static_cast<StartGamePacket&>(*canonical);
        startGame.mServerEnabledClientSideGeneration = false;
        startGame.mBlockNetworkIdsAreHashes = false;
        BinaryStream sequential;
        canonical->write(sequential);
        std::string rejected = "unchanged";
        if (packet_adapters::convertP975StartGameToP1001(sequential.mBuffer, rejected)
                != packet_adapters::StartGameConversionStatus::UnsupportedPalette || rejected != "unchanged") {
            return false;
        }
        startGame.mBlockNetworkIdsAreHashes = true;
        BinaryStream disabled;
        canonical->write(disabled);
        std::string disabledOutput;
        if (packet_adapters::convertP975StartGameToP1001(disabled.mBuffer, disabledOutput)
            == packet_adapters::StartGameConversionStatus::Converted) {
            startGame.mServerEnabledClientSideGeneration = true;
            BinaryStream enabled;
            canonical->write(enabled);
            std::string enabledOutput;
            if (enabled.mBuffer != disabled.mBuffer
                && packet_adapters::convertP975StartGameToP1001(enabled.mBuffer, enabledOutput)
                       == packet_adapters::StartGameConversionStatus::Converted
                && enabledOutput == disabledOutput) {
                return validateBlockStateHashAbi() && validateBiomeAdapterAbi()
                    && validateBossEventAdapterAbi() && validateGraphicsAdapterAbi() && validateAttributeLayerAdapterAbi();
            }
        }
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 start_game status=native_contract_rejected");
    return false;
}

bool MagicStar::validateBlockStateHashAbi() {
    try {
        unsigned propertyKinds = 0;
        for (auto name : {"minecraft:air", "minecraft:stone", "minecraft:oak_stairs", "minecraft:oak_log"}) {
            auto const& block = BlockTypeRegistry::get().getDefaultBlockState(HashedString{name});
            if (block.getTypeName() != name) { return false; }
            auto const& state = block.getSerializationId().mTags;
            auto nameTag = state.find("name");
            auto statesTag = state.find("states");
            if (nameTag == state.end() || statesTag == state.end()
                || !nameTag->second.hold(Tag::String) || !statesTag->second.hold(Tag::Compound)) { return false; }
            std::vector<packet_adapters::BlockStateHashProperty> properties;
            for (auto const& [key, value] : statesTag->second.get<CompoundTag>().mTags) {
                if (value.hold(Tag::Byte)) {
                    properties.push_back({key, static_cast<std::uint8_t>(value.get<ByteTag>().data)});
                    propertyKinds |= 1;
                } else if (value.hold(Tag::Int)) {
                    properties.push_back({key, static_cast<std::int32_t>(value.get<IntTag>().data)});
                    propertyKinds |= 2;
                } else if (value.hold(Tag::String)) {
                    properties.push_back({key, std::string_view(value.get<StringTag>())});
                    propertyKinds |= 4;
                } else { return false; }
            }
            auto hash = packet_adapters::blockStateNetworkHash(nameTag->second.get<StringTag>(), properties);
            if (!hash || *hash != block.computeRawSerializationIdHashForNetwork()
                || *hash != block.mSerializationIdHashForNetwork) { return false; }
        }
        if (propertyKinds != 7) { return false; }
        getSelf().getLogger().info("MagicStar p1001 blocks status=native_state_hash_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 blocks status=native_state_hash_contract_rejected");
    return false;
}

bool MagicStar::validateAttributeLayerAdapterAbi() {
    try {
        auto append32 = [](std::string& bytes, std::uint32_t value) {
            for (unsigned index = 0; index < 4; ++index) {
                bytes.push_back(static_cast<char>(value >> (index * 8)));
            }
        };
        auto text = [](std::string& bytes, std::string_view value) {
            packet_adapters::wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(value.size()));
            bytes.append(value);
        };
        std::string settings;
        append32(settings, 7);
        append32(settings, std::bit_cast<std::uint32_t>(0.25f));
        settings.append("\x01\x01", 2);
        std::string named;
        text(named, "synthetic");
        named.push_back('\x02'); // Dimension 1, signed varint.
        std::vector<std::pair<std::string, std::string>> records;
        records.emplace_back(std::string("\0\0", 2), std::string("\0\0", 2));
        records.emplace_back(std::string(1, '\x01') + named + settings, std::string(1, '\x01') + named + settings);
        auto removal = std::string(1, '\x03') + named + std::string(1, '\x01');
        text(removal, "minecraft:synthetic");
        records.emplace_back(removal, removal);
        constexpr std::array<std::string_view, 8> boolOperations{
            "override", "alpha_blend", "and", "nand", "or", "nor", "xor", "xnor"
        };
        // The pinned native reader rewrites "minimum" to "multiply". Header enum
        // members alone cannot establish those two operations' native semantics.
        constexpr std::array<std::string_view, 5> floatOperations{
            "override", "alpha_blend", "add", "subtract", "multiply"
        };
        constexpr std::array<std::string_view, 5> colourOperations{
            "override", "alpha_blend", "add", "subtract", "multiply"
        };
        for (unsigned type = 0; type < 3; ++type) {
            auto operations = type == 0 ? std::span<std::string_view const>(boolOperations) : type == 1
                ? std::span<std::string_view const>(floatOperations) : std::span<std::string_view const>(colourOperations);
            for (std::size_t operation = 0; operation < operations.size(); ++operation) {
                for (unsigned transition = 0; transition < 2; ++transition) {
                    std::string attribute(1, static_cast<char>(type));
                    if (type == 0) { attribute.push_back('\x01'); }
                    else if (type == 1) { append32(attribute, std::bit_cast<std::uint32_t>(0.5f)); }
                    else {
                        for (std::uint32_t channel : {0U, 64U, 128U, 255U}) {
                            append32(attribute, channel);
                        }
                    }
                    text(attribute, operations[operation]);
                    auto targetAttribute = attribute;
                    if (type == 1) {
                        std::string limits(1, '\x01');
                        append32(limits, std::bit_cast<std::uint32_t>(-1.0f));
                        limits.push_back('\x01');
                        append32(limits, std::bit_cast<std::uint32_t>(1.0f));
                        attribute.append(limits);
                        targetAttribute.append(limits);
                    }
                    auto environment = [&](std::string const& value) {
                        std::string bytes;
                        text(bytes, "minecraft:synthetic");
                        bytes.push_back(static_cast<char>(transition));
                        if (transition) { bytes.append(value); }
                        bytes.append(value);
                        bytes.push_back(static_cast<char>(transition));
                        if (transition) { bytes.append(value); }
                        append32(bytes, transition ? 3 : 0);
                        append32(bytes, transition ? 9 : 0);
                        text(bytes, "linear");
                        return bytes;
                    };
                    auto nativeEnvironment = environment(attribute);
                    auto targetEnvironment = environment(targetAttribute) + std::string(5, '\0');
                    auto prefix = std::string(1, '\x02') + named + std::string(1, '\x01');
                    records.emplace_back(prefix + nativeEnvironment, prefix + targetEnvironment);
                    std::string layer("\0\x01", 2);
                    text(layer, "synthetic");
                    auto targetLayer = layer + std::string(1, '\0');
                    auto tail = std::string(1, '\x02') + settings + std::string(1, '\x01');
                    records.emplace_back(layer + tail + nativeEnvironment, targetLayer + tail + targetEnvironment);
                }
            }
        }
        auto initial = MinecraftPackets::createPacket(MinecraftPacketIds::ClientboundAttributeLayerSyncPacket);
        if (!initial) { return false; }
        BinaryStream initialBytes;
        initial->write(initialBytes);
        if (initialBytes.mBuffer != records.front().first) {
            getSelf().getLogger().warn("MagicStar p1001 attribute_layers status=native_default_rejected");
            return false;
        }
        for (std::size_t sample = 0; sample < records.size(); ++sample) {
            auto const& [source, target] = records[sample];
            auto native = MinecraftPackets::createPacket(MinecraftPacketIds::ClientboundAttributeLayerSyncPacket);
            ReadOnlyBinaryStream input(std::string_view(source), false);
            if (!native || !native->_read(input) || input.mHasOverflowed || input.mReadPointer != source.size()
                || static_cast<ClientboundAttributeLayerSyncPacket const&>(*native).mData.get().index()
                    != static_cast<unsigned char>(source.front())) {
                getSelf().getLogger().warn(
                    "MagicStar p1001 attribute_layers status=native_read_rejected case={} consumed={} bytes={} overflow={}",
                    sample, input.mReadPointer, source.size(), input.mHasOverflowed
                );
                return false;
            }
            BinaryStream rewritten;
            native->write(rewritten);
            std::string converted;
            auto status = packet_adapters::convertP975AttributeLayerBodyToP1001(rewritten.mBuffer, converted);
            if (rewritten.mBuffer != source || status != packet_adapters::P1001AttributeLayerStatus::Converted
                || converted != target) {
                getSelf().getLogger().warn(
                    "MagicStar p1001 attribute_layers status=native_roundtrip_rejected case={} native_match={} target_match={} conversion={}",
                    sample, rewritten.mBuffer == source, converted == target, static_cast<int>(status)
                );
                return false;
            }
        }
        getSelf().getLogger().info("MagicStar p1001 attribute_layers status=native_contract_verified cases={}", records.size());
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 attribute_layers status=native_contract_rejected");
    return false;
}

bool MagicStar::validateGraphicsAdapterAbi() {
    try {
        for (unsigned sample = 0; sample < 4; ++sample) {
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::GraphicsParameterOverridePacket);
            if (!packet || packet->getId() != MinecraftPacketIds::GraphicsParameterOverridePacket) { return false; }
            auto& graphics = static_cast<GraphicsOverrideParameterPacket&>(*packet);
            graphics.mKeyframes.get().clear();
            graphics.mFloatValue.get().reset();
            graphics.mVec3Value.get().reset();
            graphics.mBiomeID.get() = sample == 0 ? "" : "minecraft:synthetic";
            graphics.mParameterId = sample == 1 ? GraphicsOverrideParameterType::SkyZenithColor
                : sample == 3 ? GraphicsOverrideParameterType::SunColor : GraphicsOverrideParameterType::HorizonBlendMin;
            graphics.mResetParameter = sample == 0;
            std::string expected;
            if (sample == 1) {
                graphics.mKeyframes.get().emplace(2.5f, Vec3{1.25f, -3.5f, 4.75f});
                expected.append("\x01\x00\x00\x20\x40\x00\x00\xa0\x3f\x00\x00\x60\xc0\x00\x00\x98\x40", 17);
            } else { expected.push_back('\0'); }
            expected.push_back(sample == 2 ? '\x01' : '\0');
            if (sample == 2) {
                graphics.mFloatValue.get() = 0.5f;
                expected.append("\x00\x00\x00\x3f", 4);
            }
            expected.push_back(sample == 3 ? '\x01' : '\0');
            if (sample == 3) {
                graphics.mVec3Value.get() = Vec3{6, 7, 8};
                expected.append("\x00\x00\xc0\x40\x00\x00\xe0\x40\x00\x00\x00\x41", 12);
            }
            packet_adapters::wire::appendVarUInt32(expected, static_cast<std::uint32_t>(graphics.mBiomeID.get().size()));
            expected.append(graphics.mBiomeID.get());
            expected.push_back(static_cast<char>(graphics.mParameterId));
            expected.push_back(sample == 0 ? '\x01' : '\0');
            BinaryStream stream;
            packet->write(stream);
            if (stream.mBuffer != expected) {
                getSelf().getLogger().warn("MagicStar p1001 graphics status=native_write_contract_rejected");
                return false;
            }
            auto target = expected;
            target.insert(target.size() - 2, 1, '\0');
            std::string converted;
            if (packet_adapters::convertP975GraphicsBodyToP1001(expected, converted)
                    != packet_adapters::P1001GraphicsStatus::Converted || converted != target) { return false; }
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::GraphicsParameterOverridePacket);
            ReadOnlyBinaryStream input(std::string_view(expected), false);
            if (!decoded || !decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                getSelf().getLogger().warn("MagicStar p1001 graphics status=native_read_contract_rejected");
                return false;
            }
            auto const& restored = static_cast<GraphicsOverrideParameterPacket const&>(*decoded);
            if (restored.mParameterId != graphics.mParameterId || restored.mResetParameter != graphics.mResetParameter
                || restored.mBiomeID.get() != graphics.mBiomeID.get()
                || restored.mKeyframes.get().size() != graphics.mKeyframes.get().size()
                || restored.mFloatValue.get() != graphics.mFloatValue.get()
                || restored.mVec3Value.get().has_value() != graphics.mVec3Value.get().has_value()) { return false; }
            BinaryStream roundtrip;
            decoded->write(roundtrip);
            if (roundtrip.mBuffer != expected) {
                getSelf().getLogger().warn("MagicStar p1001 graphics status=native_roundtrip_contract_rejected");
                return false;
            }
        }
        getSelf().getLogger().info("MagicStar p1001 graphics status=native_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 graphics status=native_contract_rejected");
    return false;
}

bool MagicStar::validateBossEventAdapterAbi() {
    try {
        for (unsigned type = 0; type <= 8; ++type) {
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::BossEvent);
            if (!packet || packet->getId() != MinecraftPacketIds::BossEvent) {
                return false;
            }
            auto& boss = static_cast<BossEventPacket&>(*packet);
            boss.mBossID.get().rawID = -7;
            boss.mPlayerID.get().rawID = 11;
            boss.mEventType = static_cast<BossEventUpdateType>(type);
            boss.mName.get().mUnredactedString = "synthetic";
            boss.mName.get().mRedactedString = "clean";
            boss.mHealthPercent = 0.25f;
            boss.mColor = BossBarColor::White;
            boss.mOverlay = BossBarOverlay::Notched12;
            boss.mDarkenScreen = static_cast<uchar>(boss.FLAG_DARKEN);
            boss.mCreateWorldFog = static_cast<uchar>(boss.FLAG_FOG);
            std::string expected("\x0d\x16", 2);
            expected.push_back(static_cast<char>(type));
            expected.append("\x09synthetic\x05" "clean", 16);
            expected.append("\x00\x00\x80\x3e\x07\x03", 6);
            BinaryStream stream;
            packet->write(stream);
            std::string legacy(1, '\x0d');
            std::optional<std::size_t> legacyVisualFlags;
            legacy.push_back(static_cast<char>(type));
            if (type == 0 || type == 5) { legacy.append(expected.substr(3, 16)); }
            if (type == 0 || type == 4) { legacy.append("\x00\x00\x80\x3e", 4); }
            if (type == 1 || type == 3 || type == 8) { legacy.push_back('\x16'); }
            if (type == 0 || type == 6) {
                legacyVisualFlags = legacy.size();
                legacy.append(2, '\0');
            }
            if (type == 0 || type == 6 || type == 7) { legacy.append("\x07\x03", 2); }
            if (legacyVisualFlags && stream.mBuffer.size() == legacy.size()) {
                // The removed visual word is intentionally opaque; verify its position/width, not obsolete semantics.
                legacy.replace(*legacyVisualFlags, 2, stream.mBuffer, *legacyVisualFlags, 2);
            }
            if (stream.mBuffer != legacy) {
                getSelf().getLogger().warn("MagicStar p1001 bosses status=native_layout_rejected type={}", type);
                return false;
            }
            std::string target(1, '\x0d');
            target.push_back(type == 1 || type == 3 || type == 8 ? '\x16' : '\0');
            target.push_back(static_cast<char>(type));
            if (type == 0 || type == 5) { target.append(expected.substr(3, 16)); }
            else { target.append(2, '\0'); }
            if (type == 0 || type == 4) { target.append("\x00\x00\x80\x3e", 4); }
            else { target.append(4, '\0'); }
            if (type == 0 || type == 6 || type == 7) { target.append("\x07\x03", 2); }
            else { target.append(2, '\0'); }
            std::string converted;
            if (packet_adapters::convertP975BossBodyToP1001(legacy, converted)
                    != packet_adapters::P1001BossStatus::Converted || converted != target) {
                return false;
            }
            auto frame = std::string(1, '\x4a') + converted;
            if (packet_adapters::validateP1001BossRecord(frame) != packet_adapters::P1001BossStatus::Valid) {
                return false;
            }
            if (type == 1 || type == 3 || type == 8) {
                auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::BossEvent);
                auto acknowledgement = std::string(1, '\x4a') + expected;
                if (packet_adapters::convertP1001BossAcknowledgementToP975(acknowledgement, converted)
                        != packet_adapters::P1001BossStatus::Converted
                    || converted != std::string(1, '\x4a') + legacy) { return false; }
                ReadOnlyBinaryStream input(std::string_view(converted).substr(1), false);
                if (!decoded || !decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != legacy.size()) {
                    getSelf().getLogger().warn("MagicStar p1001 bosses status=native_ack_contract_rejected");
                    return false;
                }
                auto const& restored = static_cast<BossEventPacket const&>(*decoded);
                if (restored.mBossID.get().rawID != -7 || restored.mPlayerID.get().rawID != 11
                    || restored.mEventType != static_cast<BossEventUpdateType>(type)) {
                    return false;
                }
            }
        }
        getSelf().getLogger().info("MagicStar p1001 bosses status=native_legacy_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 bosses status=native_contract_rejected");
    return false;
}

bool MagicStar::validateBiomeAdapterAbi() {
    try {
        std::string body("\x01\x00\x00\x2a\x00", 5);
        auto append32 = [&](std::uint32_t bits) {
            for (unsigned byte = 0; byte < 4; ++byte) {
                body.push_back(static_cast<char>((bits >> (byte * 8)) & 0xffU));
            }
        };
        for (float value : std::array{0.25f, 0.5f, 0.75f, 1.0f, 1.25f}) {
            append32(std::bit_cast<std::uint32_t>(value));
        }
        append32(0xff102030U);
        body.append("\x01\x01\x01\x01\x00\x01", 6); // Rain, tag index 1, chunk-generation presence.
        body.append(9, '\0');
        body.append("\x01\x01", 2); // Surface builder and material.
        for (unsigned material = 1; material <= 6; ++material) {
            append32(material);
        }
        body.append("\x01\x00\x01\x00\x00\x00\x00", 7);
        body.append("\x01\x00\x00\x01\x00\x01\x01", 7); // Subsurface builder with Mesa data.
        append32(7);
        append32(8);
        body.append("\x01\x00\x00\x00\x02", 5);
        for (std::string_view text : {"magicstar:synthetic", "synthetic_tag"}) {
            packet_adapters::wire::appendVarUInt32(body, static_cast<std::uint32_t>(text.size()));
            body.append(text);
        }
        auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::BiomeDefinitionList);
        if (!packet || packet->getId() != MinecraftPacketIds::BiomeDefinitionList) {
            return false;
        }
        ReadOnlyBinaryStream input(std::string_view(body), false);
        if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != body.size()) {
            getSelf().getLogger().warn("MagicStar p1001 biomes status=native_read_contract_rejected");
            return false;
        }
        auto const& biomes = static_cast<BiomeDefinitionListPacket const&>(*packet);
        auto const& definitions = biomes.mBiomeData.get();
        auto const& strings = biomes.mStringList.get().mStrings.get();
        if (definitions.size() != 1 || !definitions.contains(0) || strings.size() != 2
            || strings[0] != "magicstar:synthetic" || strings[1] != "synthetic_tag") {
            return false;
        }
        auto const& biome = definitions.at(0);
        auto const& generation = biome.mChunkGenData.get();
        if (!biome.mRain || !biome.mTags.get() || biome.mTags.get()->mTags.get() != std::vector<ushort>{1}
            || !generation || !generation->mSurfaceBuilderData.get() || !generation->mSubsurfaceBuilderData.get()) {
            return false;
        }
        auto const& surface = *generation->mSurfaceBuilderData.get();
        auto const& subsurface = *generation->mSubsurfaceBuilderData.get();
        if (!surface.mSurfaceMaterials.get() || surface.mSurfaceMaterials.get()->mSeaFloorDepth != 6
            || !surface.mHasDefaultOverworldSurface || !surface.mHasFrozenOceanSurface
            || !subsurface.mHasSwampSurface || !subsurface.mHasTheEndSurface || !subsurface.mMesaSurface.get()
            || subsurface.mMesaSurface.get()->mClayMaterial != 7 || subsurface.mMesaSurface.get()->mHardClayMaterial != 8) {
            return false;
        }
        BinaryStream output;
        packet->write(output);
        if (output.mBuffer != body) {
            getSelf().getLogger().warn("MagicStar p1001 biomes status=native_write_contract_rejected");
            return false;
        }
        getSelf().getLogger().info("MagicStar p1001 biomes status=native_builder_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 biomes status=native_contract_rejected");
    return false;
}

bool MagicStar::validateChunkRequestAdapterAbi() {
    try {
        SubChunkRequestPacket canonical;
        canonical.mDimensionType.get() = DimensionType{0};
        canonical.mCenterPos.get() = SubChunkPos{3, -2, 5};
        canonical.mRequestCount = 2;
        canonical.mArePositionsAbsolute = false;
        auto& offsets = canonical.mSubChunkPosOffsets.get();
        offsets.resize(2);
        offsets[0].mX = 1; offsets[0].mY = -1; offsets[0].mZ = 0;
        offsets[1].mX = -2; offsets[1].mY = 0; offsets[1].mZ = 3;
        BinaryStream stream;
        canonical.write(stream);
        // Distinguish the native field order, signed varints and uint32 count using artificial values.
        constexpr std::string_view expected("\x00\x06\x03\x0a\x02\x00\x00\x00\x01\xff\x00\xfe\x00\x03", 14);
        if (stream.mBuffer == expected) {
            return validateClientCacheAdapterAbi() && validatePredictionAdapterAbi() && validateDiagnosticsAdapterAbi()
                && validateChunkDeliveryAbi();
        }
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 chunk_requests status=native_contract_rejected");
    return false;
}

bool MagicStar::validateChunkDeliveryAbi() {
    try {
        for (unsigned enabled = 0; enabled < 2; ++enabled) {
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ClientCacheStatus);
            if (!packet || packet->getId() != MinecraftPacketIds::ClientCacheStatus) { return false; }
            auto& cache = static_cast<ClientCacheStatusPacket&>(*packet);
            cache.mEnabled = enabled != 0;
            BinaryStream output;
            packet->write(output);
            std::string expected(1, static_cast<char>(enabled));
            if (output.mBuffer != expected) { return false; }
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::ClientCacheStatus);
            if (!decoded || decoded->getId() != MinecraftPacketIds::ClientCacheStatus) { return false; }
            ReadOnlyBinaryStream input(std::string_view(expected), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()
                || static_cast<ClientCacheStatusPacket const&>(*decoded).mEnabled != (enabled != 0)) { return false; }
            std::string frame;
            packet_adapters::wire::appendVarUInt32(frame, 129U | (1U << 10) | (2U << 12));
            frame.append(expected);
            std::string converted = "unchanged";
            auto status = packet_adapters::convertP1001InboundPacket(frame, converted);
            if (enabled == 0) {
                if (status != packet_adapters::P1001InboundStatus::Unchanged || converted != "unchanged") { return false; }
            } else {
                frame.back() = '\0';
                if (status != packet_adapters::P1001InboundStatus::Converted || converted != frame) { return false; }
            }
        }
        for (unsigned sample = 0; sample < 4; ++sample) {
            std::string expected("\x06\x0a\x00", 3);
            packet_adapters::wire::appendVarUInt32(expected, sample == 2 ? 0xfffffffeU : sample == 3 ? 0xffffffffU : sample * 2U);
            if (sample == 2) { expected.append("\x05\x00", 2); }
            expected.append("\x00\x03xyz", 5);
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::FullChunkData);
            if (!packet || packet->getId() != MinecraftPacketIds::FullChunkData) { return false; }
            ReadOnlyBinaryStream input(std::string_view(expected), false);
            if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                getSelf().getLogger().warn("MagicStar p1001 chunks status=native_level_read_rejected"); return false;
            }
            BinaryStream output;
            packet->write(output);
            if (output.mBuffer != expected || packet_adapters::validateUncachedLevelChunkBody(expected)
                    != packet_adapters::P1001ChunkDeliveryStatus::Uncached) {
                getSelf().getLogger().warn("MagicStar p1001 chunks status=native_level_write_rejected"); return false;
            }
        }
        for (unsigned sample = 0; sample < 5; ++sample) {
            std::string expected("\x00\x00\x06\x03\x0a\x01\x00\x00\x00\x01\xff\x00", 12);
            expected.push_back(sample == 0 ? '\x06' : sample == 1 ? '\x01' : '\x02');
            if (sample == 1) {
                auto const& air = BlockTypeRegistry::get().getDefaultBlockState(HashedString{"minecraft:air"});
                std::string payload("\x09\x01\xfd\x01", 4);
                auto id = static_cast<std::uint32_t>(air.getRuntimeId());
                packet_adapters::wire::appendVarUInt32(payload, (id << 1) ^ (0U - (id >> 31)));
                packet_adapters::wire::appendVarUInt32(expected, static_cast<std::uint32_t>(payload.size()));
                expected.append(payload);
            } else { expected.push_back('\0'); }
            for (unsigned map = 0; map < 2; ++map) {
                auto type = sample == 2 ? 1U : sample == 3 ? map + 2U : sample == 4 ? (map == 0 ? 1U : 4U) : 0U;
                expected.push_back(static_cast<char>(type));
                if (type == 1) {
                    for (unsigned column = 0; column < 256; ++column) {
                        expected.push_back(static_cast<char>(column + map));
                    }
                }
            }
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::SubChunkPacket);
            if (!packet || packet->getId() != MinecraftPacketIds::SubChunkPacket) { return false; }
            ReadOnlyBinaryStream input(std::string_view(expected), false);
            if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                getSelf().getLogger().warn("MagicStar p1001 chunks status=native_subchunk_read_rejected"); return false;
            }
            BinaryStream output;
            packet->write(output);
            if (output.mBuffer != expected || packet_adapters::validateUncachedSubChunkBody(expected)
                    != packet_adapters::P1001ChunkDeliveryStatus::Uncached) {
                getSelf().getLogger().warn("MagicStar p1001 chunks status=native_subchunk_write_rejected"); return false;
            }
        }
        if (!validateSubChunkStorageAbi()) { return false; }
        getSelf().getLogger().info("MagicStar p1001 chunks status=native_uncached_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 chunks status=native_uncached_contract_rejected");
    return false;
}

bool MagicStar::validateSubChunkStorageAbi() {
    try {
        std::vector<Block const*> blocks;
        std::size_t hashMatches = 0;
        std::uint32_t storageWidths = 0;
        std::size_t voxels = 0;
        for (auto name : {"minecraft:air", "minecraft:stone", "minecraft:dirt", "minecraft:grass_block",
                          "minecraft:oak_log", "minecraft:oak_stairs", "minecraft:glass", "minecraft:water",
                          "minecraft:lava", "minecraft:sand", "minecraft:gravel", "minecraft:bedrock",
                          "minecraft:obsidian", "minecraft:coal_ore", "minecraft:iron_ore", "minecraft:gold_ore",
                          "minecraft:diamond_ore", "minecraft:redstone_ore"}) {
            auto const& block = BlockTypeRegistry::get().getDefaultBlockState(HashedString{name});
            if (block.getTypeName() != name) { return false; }
            blocks.push_back(&block);
            if (block.getRuntimeId() == block.mSerializationIdHashForNetwork) { ++hashMatches; }
        }
        for (unsigned sample = 0; sample < 5; ++sample) {
            SpinLockImpl lock;
            SubChunk subchunk(blocks[sample == 1 ? 1 : 0], false, false, lock, -4);
            if (sample >= 2) {
                auto count = sample == 4 ? blocks.size() : sample == 3 ? 6U : 3U;
                for (std::size_t index = 1; index < count; ++index) {
                    subchunk.setBlock(static_cast<ushort>(index * 17), *blocks[index]);
                }
                subchunk.setBlock(4095, *blocks[4]);
            }
            if (sample == 4) { subchunk.setExtraBlock(31, *blocks[7]); }
            auto bytes = subchunk.recalculateHashAndSerialize(true);
            auto view = packet_adapters::NetworkSubChunkView::readPrefix(bytes);
            if (!view || view->absoluteY() != -4 || view->consumedBytes() != bytes.size()) {
                getSelf().getLogger().warn("MagicStar p1001 chunk_storage status=native_prefix_rejected"); return false;
            }
            if ((sample != 0 && view->layerCount() < 1) || (sample == 4 && view->layerCount() != 2)) { return false; }
            for (std::size_t layer = 0; layer < view->layerCount(); ++layer) {
                storageWidths |= 1U << *view->bitsPerBlock(layer);
                for (ushort position = 0; position < 4096; ++position) {
                    auto const& block = layer == 0 ? subchunk.getBlock(position) : subchunk.getExtraBlock(position);
                    if (view->blockNetworkId(layer, position) != std::optional<std::uint32_t>{block.getRuntimeId()}) {
                        getSelf().getLogger().warn("MagicStar p1001 chunk_storage status=native_id_rejected"); return false;
                    }
                    ++voxels;
                }
            }
        }
        auto level = ll::service::getLevel();
        auto paletteType = level ? static_cast<int>(level->getBlockPalette().getPaletteType()) : -1;
        getSelf().getLogger().info(
            "MagicStar p1001 chunk_storage status=native_network_contract_verified samples=5 storage_width_mask={} voxels={} palette_type={} sampled_hash_matches={}/{}",
            storageWidths, voxels, paletteType, hashMatches, blocks.size()
        );
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 chunk_storage status=native_contract_rejected");
    return false;
}

bool MagicStar::validateClientCacheAdapterAbi() {
    try {
        auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ClientCacheBlobStatusPacket);
        if (packet && packet->getId() == MinecraftPacketIds::ClientCacheBlobStatusPacket) {
            auto& cache = static_cast<ClientCacheBlobStatusPacket&>(*packet);
            cache.mMissingIds.get() = {0x0807060504030201ULL};
            cache.mFoundIds.get() = {0x1817161514131211ULL};
            BinaryStream stream;
            packet->write(stream);
            constexpr std::string_view expected(
                "\x01\x01\x01\x02\x03\x04\x05\x06\x07\x08\x11\x12\x13\x14\x15\x16\x17\x18", 18
            );
            if (stream.mBuffer == expected) {
                return true;
            }
        }
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 chunk_requests status=cache_contract_rejected");
    return false;
}

bool MagicStar::validatePredictionAdapterAbi() {
    try {
        for (unsigned sample = 0; sample < 2; ++sample) {
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ClientMovementPredictionSyncPacket);
            if (!packet || packet->getId() != MinecraftPacketIds::ClientMovementPredictionSyncPacket) {
                return false;
            }
            auto& prediction = static_cast<ClientMovementPredictionSyncPacket&>(*packet);
            prediction.mActorDataFlag.get().mValue = {};
            prediction.mActorDataFlag.get().mValue.set(129, sample != 0);
            prediction.mActorBoundingBox.get().mValue = {1, 2, 3};
            auto& attributes = prediction.mMovementAttributes.get();
            attributes.mMovementSpeed.get() = 4;
            attributes.mUnderwaterMovementSpeed.get() = 5;
            attributes.mLavaMovementSpeed.get() = 6;
            attributes.mJumpStrength.get() = 7;
            attributes.mHealth.get() = 8;
            attributes.mHunger.get() = 9;
            attributes.mFrictionModifier.get() = 10;
            attributes.mBounciness.get() = 11;
            attributes.mAirDragModifier.get() = 12;
            prediction.mActorID.get().rawID = -7;
            prediction.mIsFlying = true;
            std::string expected;
            if (sample == 0) {
                expected.push_back('\0');
            } else {
                expected.append(18, '\x80');
                expected.push_back('\x08');
            }
            for (float value = 1; value <= 12; value += 1) {
                auto bits = std::bit_cast<std::uint32_t>(value);
                for (unsigned byte = 0; byte < 4; ++byte) {
                    expected.push_back(static_cast<char>((bits >> (byte * 8)) & 0xffU));
                }
            }
            expected.append("\x0d\x01", 2);
            BinaryStream stream;
            packet->write(stream);
            if (stream.mBuffer != expected
                || packet_adapters::validateP1001PredictionFrame(std::string("\xc2\x02", 2) + expected)
                       != packet_adapters::P1001PredictionStatus::Valid) {
                getSelf().getLogger().warn("MagicStar p1001 prediction status=native_contract_rejected");
                return false;
            }
            auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::ClientMovementPredictionSyncPacket);
            if (!decoded || decoded->getId() != MinecraftPacketIds::ClientMovementPredictionSyncPacket) {
                return false;
            }
            ReadOnlyBinaryStream input(std::string_view(expected), false);
            if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                getSelf().getLogger().warn("MagicStar p1001 prediction status=native_read_contract_rejected");
                return false;
            }
            auto const& restored = static_cast<ClientMovementPredictionSyncPacket const&>(*decoded);
            auto const& restoredAttributes = restored.mMovementAttributes.get();
            if (restored.mActorDataFlag.get().mValue.test(129) != (sample != 0)
                || restored.mActorID.get().rawID != -7 || !restored.mIsFlying
                || restoredAttributes.mFrictionModifier.get() != std::optional<float>{10}
                || restoredAttributes.mBounciness.get() != std::optional<float>{11}
                || restoredAttributes.mAirDragModifier.get() != std::optional<float>{12}) {
                return false;
            }
        }
        getSelf().getLogger().info("MagicStar p1001 prediction status=native_extended_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 prediction status=native_contract_rejected");
    return false;
}

bool MagicStar::validateDiagnosticsAdapterAbi() {
    try {
        for (unsigned sample = 0; sample < 2; ++sample) {
            std::string expected;
            auto appendFixed = [&](std::uint64_t value, unsigned width) {
                for (unsigned byte = 0; byte < width; ++byte) {
                    expected.push_back(static_cast<char>((value >> (byte * 8)) & 0xffU));
                }
            };
            auto appendString = [&](std::string_view text) {
                packet_adapters::wire::appendVarUInt32(expected, static_cast<std::uint32_t>(text.size()));
                expected.append(text);
            };
            for (float value = 1; value <= 9; value += 1) { appendFixed(std::bit_cast<std::uint32_t>(value), 4); }
            packet_adapters::wire::appendVarUInt32(expected, sample * 2);
            for (unsigned counter = 0; counter < sample * 2; ++counter) {
                expected.push_back(static_cast<char>(counter + 1));
                appendFixed(0x0807060504030201ULL + counter, 8);
            }
            packet_adapters::wire::appendVarUInt32(expected, sample);
            if (sample != 0) {
                appendString("entity timing"); appendString("minecraft:pig");
                appendFixed(0x1817161514131211ULL, 8); expected.push_back('\x35');
            }
            packet_adapters::wire::appendVarUInt32(expected, sample);
            if (sample != 0) {
                appendString("system timing"); appendFixed(0x2827262524232221ULL, 8);
                appendFixed(0x3837363534333231ULL, 8); expected.push_back('\x49');
            }
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ServerboundDiagnosticsPacket);
            if (!packet || packet->getId() != MinecraftPacketIds::ServerboundDiagnosticsPacket) { return false; }
            ReadOnlyBinaryStream input(std::string_view(expected), false);
            if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                getSelf().getLogger().warn("MagicStar p1001 diagnostics status=native_read_contract_rejected");
                return false;
            }
            BinaryStream stream;
            packet->write(stream);
            if (stream.mBuffer != expected) {
                getSelf().getLogger().warn("MagicStar p1001 diagnostics status=native_write_contract_rejected");
                return false;
            }
            std::string header;
            packet_adapters::wire::appendVarUInt32(header, 315U | (1U << 10) | (2U << 12));
            std::string client = header + expected;
            client.push_back(static_cast<char>(sample));
            if (sample != 0) {
                client.append("\x05scope\x02  ", 9);
                for (unsigned byte = 0; byte < 24; ++byte) { client.push_back(static_cast<char>(byte + 1)); }
            }
            std::string converted;
            if (packet_adapters::convertP1001DiagnosticsFrameToP975(client, converted)
                    != packet_adapters::P1001DiagnosticsStatus::Converted || converted != header + expected) {
                return false;
            }
        }
        getSelf().getLogger().info("MagicStar p1001 diagnostics status=native_prefix_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 diagnostics status=native_contract_rejected");
    return false;
}

bool MagicStar::validateInventoryAdapterAbi() {
    try {
        for (auto [id, kind] : std::array{
                 std::pair{MinecraftPacketIds::InventoryContent, packet_adapters::P1001InventoryPacket::InventoryContent},
                 std::pair{MinecraftPacketIds::MobArmorEquipment, packet_adapters::P1001InventoryPacket::ArmorEquipment}}) {
            auto canonical = MinecraftPackets::createPacket(id);
            if (!canonical || canonical->getId() != id) {
                getSelf().getLogger().warn("MagicStar p1001 inventory status=native_contract_rejected");
                return false;
            }
            BinaryStream stream;
            canonical->write(stream);
            std::string converted;
            if (packet_adapters::convertP975InventoryBodyToP1001(kind, stream.mBuffer, converted)
                != packet_adapters::P1001InventoryStatus::Converted) {
                getSelf().getLogger().warn("MagicStar p1001 inventory status=native_contract_rejected");
                return false;
            }
        }
        return validateNonAirItemAdapterAbi() && validateInventorySlotAbi();
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 inventory status=native_contract_rejected");
    return false;
}

bool MagicStar::validateInventorySlotAbi() {
    try {
        struct Sample { std::string_view name; int count; int auxiliary; };
        for (auto sample : std::array{Sample{"minecraft:air", 0, 0}, Sample{"minecraft:stone", 3, 0},
                                     Sample{"minecraft:diamond_sword", 1, 7}, Sample{"minecraft:shield", 1, 0}}) {
            std::unique_ptr<ItemStackBase> owned(new ItemStack(sample.name, sample.count, sample.auxiliary, nullptr));
            auto const& stack = static_cast<ItemStack const&>(*owned);
            for (int netId : {0, 17}) {
                if (owned->isNull() && netId != 0) { continue; }
                for (unsigned envelope = 0; envelope < 2; ++envelope) {
                    auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::InventorySlot);
                    if (!packet || packet->getId() != MinecraftPacketIds::InventorySlot) { return false; }
                    auto& slot = static_cast<InventorySlotPacket&>(*packet);
                    static_cast<InventorySlotPacketPayload&>(slot) = InventorySlotPacketPayload(static_cast<ContainerID>(0), 129, stack);
                    slot.mItem.get().mIncludeNetIds = true;
                    slot.mItem.get().mNetIdVariant.get() = ItemStackNetId{netId};
                    slot.mFullContainerName.get().reset();
                    slot.mStorageItem.get().reset();
                    if (envelope != 0) {
                        auto& container = slot.mFullContainerName.get().emplace();
                        container.mName = static_cast<ContainerEnumName>(7);
                        container.mDynamicId.get() = 0x01020304U;
                        auto& storage = slot.mStorageItem.get().emplace(stack);
                        storage.mIncludeNetIds = true;
                        storage.mNetIdVariant.get() = ItemStackNetId{netId};
                    }
                    BinaryStream output;
                    packet->write(output);
                    auto parsed = packet_adapters::P1001InventorySlotView::read(output.mBuffer);
                    auto matches = [&](packet_adapters::ModernSlotItemView const& item, NetworkItemStackDescriptor const& descriptor) {
                        return item.id == owned->getId() && item.count == descriptor.mStackSize
                            // Empty descriptor auxiliary values are sentinels; the wire uses canonical air metadata.
                            && item.metadata == (owned->isNull() ? 0U : static_cast<std::uint32_t>(static_cast<std::int32_t>(descriptor.getAuxValue())))
                            && item.stackId.value_or(0) == netId && item.blockId == descriptor.mBlockRuntimeId
                            && item.extra == descriptor.mUserDataBuffer.get();
                    };
                    if (!parsed || parsed->window != 0 || parsed->slot != 129 || !matches(parsed->item, slot.mItem.get())
                        || parsed->container.has_value() != (envelope != 0) || parsed->storage.has_value() != (envelope != 0)) {
                        unsigned fields = 0;
                        if (parsed) {
                            fields |= parsed->item.id == owned->getId() ? 1U : 0U;
                            fields |= parsed->item.count == slot.mItem.get().mStackSize ? 2U : 0U;
                            fields |= parsed->item.metadata == (owned->isNull() ? 0U : static_cast<std::uint32_t>(static_cast<std::int32_t>(slot.mItem.get().getAuxValue()))) ? 4U : 0U;
                            fields |= parsed->item.stackId.value_or(0) == netId ? 8U : 0U;
                            fields |= parsed->item.blockId == slot.mItem.get().mBlockRuntimeId ? 16U : 0U;
                            fields |= parsed->item.extra == slot.mItem.get().mUserDataBuffer.get() ? 32U : 0U;
                        }
                        getSelf().getLogger().warn("MagicStar p1001 inventory_slot status=native_fields_rejected sample={} net={} envelope={} bytes={} parsed={} fields={}", sample.name, netId, envelope, output.mBuffer.size(), parsed.has_value(), fields); return false;
                    }
                    if (envelope != 0 && (parsed->container->name != 7 || parsed->container->dynamicId != std::optional<std::uint32_t>{0x01020304U}
                        || !matches(*parsed->storage, *slot.mStorageItem.get()))) { return false; }
                    auto decoded = MinecraftPackets::createPacket(MinecraftPacketIds::InventorySlot);
                    if (!decoded || decoded->getId() != MinecraftPacketIds::InventorySlot) { return false; }
                    ReadOnlyBinaryStream input(std::string_view(output.mBuffer), false);
                    if (!decoded->_read(input) || input.mHasOverflowed || input.mReadPointer != output.mBuffer.size()) { return false; }
                    BinaryStream roundtrip;
                    decoded->write(roundtrip);
                    if (roundtrip.mBuffer != output.mBuffer) { return false; }
                }
            }
        }
        getSelf().getLogger().info("MagicStar p1001 inventory_slot status=native_modern_contract_verified samples=14");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 inventory_slot status=native_contract_rejected");
    return false;
}

bool MagicStar::validateNonAirItemAdapterAbi() {
    try {
        struct ItemSample { std::string_view name; int count; int auxiliary; };
        auto append16 = [](std::string& bytes, std::uint32_t value) {
            bytes.push_back(static_cast<char>(value & 0xffU));
            bytes.push_back(static_cast<char>((value >> 8) & 0xffU));
        };
        auto appendSigned = [](std::string& bytes, std::uint32_t bits) {
            packet_adapters::wire::appendVarUInt32(bytes, (bits << 1) ^ (0U - (bits >> 31)));
        };
        for (auto sample : std::array{ItemSample{"minecraft:stone", 3, 0},
                                     ItemSample{"minecraft:diamond_sword", 1, 7},
                                     ItemSample{"minecraft:shield", 1, 0}}) {
            // Base virtual ownership keeps destruction in the native object implementation.
            std::unique_ptr<ItemStackBase> item(new ItemStack(sample.name, sample.count, sample.auxiliary, nullptr));
            if (item->isNull() || item->getId() == 0) {
                getSelf().getLogger().warn("MagicStar p1001 items status=named_contract_unavailable");
                return false;
            }
            auto const& stack = static_cast<ItemStack const&>(*item);
            for (int netId : {0, 17}) {
                auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryContent);
                if (!packet || packet->getId() != MinecraftPacketIds::InventoryContent) {
                    return false;
                }
                auto& inventory = static_cast<InventoryContentPacket&>(*packet);
                inventory.mInventoryId = static_cast<ContainerID>(0);
                inventory.mFullContainerName.get().mName = static_cast<ContainerEnumName>(0);
                inventory.mFullContainerName.get().mDynamicId.get().reset();
                inventory.mSlots.get().emplace_back(stack);
                auto& descriptor = inventory.mSlots.get().front();
                descriptor.mIncludeNetIds = netId != 0;
                descriptor.mNetIdVariant.get() = ItemStackNetId{netId};
                auto idBits = static_cast<std::uint32_t>(static_cast<std::int32_t>(item->getId()));
                auto metadata = static_cast<std::uint32_t>(static_cast<std::int32_t>(descriptor.getAuxValue()));
                auto count = static_cast<std::uint32_t>(descriptor.mStackSize);
                auto block = descriptor.mBlockRuntimeId;
                auto const& extra = descriptor.mUserDataBuffer.get();
                std::string prefix;
                appendSigned(prefix, idBits);
                append16(prefix, count);
                packet_adapters::wire::appendVarUInt32(prefix, metadata);
                // InventoryContent emits the stack-ID field even for the explicit zero-ID control.
                prefix.push_back('\x01');
                std::string suffix;
                appendSigned(suffix, block);
                packet_adapters::wire::appendVarUInt32(suffix, static_cast<std::uint32_t>(extra.size()));
                suffix.append(extra);
                std::string canonicalItem = prefix;
                appendSigned(canonicalItem, static_cast<std::uint32_t>(netId));
                canonicalItem.append(suffix);
                BinaryStream nativeInventory;
                packet->write(nativeInventory);
                if (nativeInventory.mBuffer.size() < 5 || nativeInventory.mBuffer.substr(0, 2) != std::string("\x00\x01", 2)
                    || nativeInventory.mBuffer.substr(nativeInventory.mBuffer.size() - 3) != std::string(3, '\0')) {
                    getSelf().getLogger().warn("MagicStar p1001 items status=native_inventory_envelope_rejected");
                    return false;
                }
                auto nativeItem = std::string_view(nativeInventory.mBuffer).substr(2, nativeInventory.mBuffer.size() - 5);
                if (nativeItem != canonicalItem) {
                    getSelf().getLogger().warn("MagicStar p1001 items status=native_inventory_prefix_rejected");
                    return false;
                }
                if (nativeInventory.mBuffer != std::string("\x00\x01", 2) + canonicalItem + std::string(3, '\0')) {
                    getSelf().getLogger().warn("MagicStar p1001 items status=native_inventory_contract_rejected");
                    return false;
                }
                std::string clientItem;
                append16(clientItem, idBits);
                append16(clientItem, count);
                packet_adapters::wire::appendVarUInt32(clientItem, metadata);
                clientItem.push_back('\x01');
                clientItem.push_back('\0');
                appendSigned(clientItem, static_cast<std::uint32_t>(netId));
                packet_adapters::wire::appendVarUInt32(clientItem, block);
                packet_adapters::wire::appendVarUInt32(clientItem, static_cast<std::uint32_t>(extra.size()));
                clientItem.append(extra);
                std::string converted;
                if (packet_adapters::convertP975InventoryBodyToP1001(
                        packet_adapters::P1001InventoryPacket::InventoryContent, nativeInventory.mBuffer, converted)
                        != packet_adapters::P1001InventoryStatus::Converted
                    || converted != std::string("\x00\x01", 2) + clientItem + std::string(10, '\0')) {
                    return false;
                }
                std::string clientTransaction("\x1e\x00\x00\x01\x00\x01\x01\x00\x01\x01\x00\x01\x00\x00", 14);
                clientTransaction.append(clientItem);
                clientTransaction.append(clientItem);
                if (packet_adapters::convertP1001TransactionFrameToP975(clientTransaction, converted)
                        != packet_adapters::P1001TransactionStatus::Converted
                    || converted != std::string("\x1e\x00\x00\x01\x00\x00\x00", 7) + canonicalItem + canonicalItem) {
                    return false;
                }
                auto transaction = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryTransaction);
                if (!transaction || transaction->getId() != MinecraftPacketIds::InventoryTransaction) {
                    return false;
                }
                auto& decoded = static_cast<InventoryTransactionPacket&>(*transaction);
                decoded.mIsClientSide = true;
                ReadOnlyBinaryStream input(std::string_view(converted).substr(1), false);
                if (!transaction->_read(input) || input.mHasOverflowed || input.mReadPointer != converted.size() - 1
                    || !decoded.mTransaction) {
                    getSelf().getLogger().warn("MagicStar p1001 items status=native_transaction_read_rejected");
                    return false;
                }
                auto const& actions = decoded.mTransaction->mTransaction.get().mActions.get();
                if (actions.size() != 1 || actions.begin()->second.size() != 1) {
                    return false;
                }
                auto const& restored = actions.begin()->second.front().mFromItemDescriptor.get();
                auto const* restoredNetId = restored.tryGetServerNetId();
                if (restored.getId() != item->getId() || restored.mStackSize != count
                    || restored.getAuxValue() != descriptor.getAuxValue() || restored.mBlockRuntimeId != block
                    || restored.mUserDataBuffer.get() != extra
                    || restored.mNetIdVariant.get().isValid() != descriptor.mNetIdVariant.get().isValid()
                    || (netId != 0 && (!restoredNetId || restoredNetId->mRawId != netId))) {
                    getSelf().getLogger().warn("MagicStar p1001 items status=native_transaction_values_rejected");
                    return false;
                }
            }
        }
        getSelf().getLogger().info("MagicStar p1001 items status=native_nonair_contract_verified");
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 items status=native_nonair_contract_rejected");
    return false;
}

bool MagicStar::validateSoundAdapterAbi() {
    try {
        auto identity = soundIdentityFromId(2);
        auto reverse = soundIdentityFromName("step");
        auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::LevelSoundEvent);
        if (identity && identity->name == "step" && reverse && reverse->canonicalId == 2
            && packet && packet->getId() == MinecraftPacketIds::LevelSoundEvent) {
            auto& sound = static_cast<LevelSoundEventPacket&>(*packet);
            sound.mEventId = SharedTypes::Legacy::LevelSoundEvent::Step;
            sound.mPos.get() = Vec3{1.25f, 2.5f, -3.75f};
            sound.mData = -7;
            sound.mActorIdentifier.get() = "minecraft:player";
            sound.mActor.get().rawID = 0x0807060504030201LL;
            sound.mIsBaby = true;
            sound.mIsGlobal = false;
            sound.mFireAtPosition.get() = Vec3{4, 5, 6};
            BinaryStream stream;
            packet->write(stream);
            constexpr std::string_view expected(
                "\x02\x00\x00\xa0\x3f\x00\x00\x20\x40\x00\x00\x70\xc0\x0d\x10"
                "minecraft:player\x01\x00\x01\x02\x03\x04\x05\x06\x07\x08\x01"
                "\x00\x00\x80\x40\x00\x00\xa0\x40\x00\x00\xc0\x40", 54
            );
            std::string converted;
            std::string roundtrip;
            if (stream.mBuffer == expected
                && packet_adapters::convertP975SoundBodyToP1001(stream.mBuffer, *identity, converted)
                    == packet_adapters::P1001SoundStatus::Converted
                && packet_adapters::convertP1001SoundFrameToP975(std::string(1, '\x7b') + converted, *reverse, roundtrip)
                    == packet_adapters::P1001SoundStatus::Converted
                && roundtrip == std::string(1, '\x7b') + stream.mBuffer) {
                return true;
            }
        }
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 sound status=native_contract_rejected");
    return false;
}

bool MagicStar::validateTransactionAdapterAbi() {
    try {
        auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::InventoryTransaction);
        if (packet && packet->getId() == MinecraftPacketIds::InventoryTransaction) {
            auto& transaction = static_cast<InventoryTransactionPacket&>(*packet);
            transaction.mIsClientSide = true;
            transaction.mLegacyRequestId.get().mRawId = 0;
            transaction.mLegacySetItemSlots.get().clear();
            transaction.mTransaction = ComplexInventoryTransaction::fromType(
                ComplexInventoryTransaction::Type::NormalTransaction
            );
            if (transaction.mTransaction.get()) {
                BinaryStream stream;
                packet->write(stream);
                if (stream.mBuffer == std::string(3, '\0')) {
                    transaction.mLegacyRequestId.get().mRawId = -2;
                    transaction.mLegacySetItemSlots.get().push_back({static_cast<ContainerEnumName>(0), {2, 5}});
                    BinaryStream legacy;
                    packet->write(legacy);
                    constexpr std::string_view expected("\x03\x01\x00\x02\x02\x05\x00\x00", 8);
                    if (legacy.mBuffer != expected) {
                        getSelf().getLogger().warn("MagicStar p1001 transactions status=legacy_contract_rejected");
                        return false;
                    }
                    transaction.mLegacyRequestId.get().mRawId = 0;
                    transaction.mLegacySetItemSlots.get().clear();
                    for (int request : std::array{1, -1, -3, -2147483647 - 1}) {
                        transaction.mLegacyRequestId.get().mRawId = request;
                        BinaryStream requestStream;
                        packet->write(requestStream);
                        std::string requestBody;
                        auto bits = static_cast<std::uint32_t>(request);
                        packet_adapters::wire::appendVarUInt32(requestBody, (bits << 1) ^ (0U - (bits >> 31)));
                        bool nativeLegacy = request < -1 && (request & 1) == 0;
                        requestBody.append(nativeLegacy ? 3 : 2, '\0');
                        if (requestStream.mBuffer != requestBody) {
                            getSelf().getLogger().warn("MagicStar p1001 transactions status=request_contract_rejected");
                            return false;
                        }
                    }
                    transaction.mLegacyRequestId.get().mRawId = 0;
                    constexpr std::string_view positions(
                        "\x00\x00\x80\x3f\x00\x00\x00\x40\x00\x00\x40\x40"
                        "\x00\x00\x80\x40\x00\x00\xa0\x40\x00\x00\xc0\x40", 24
                    );
                    for (unsigned type = 0; type <= 4; ++type) {
                        transaction.mTransaction = ComplexInventoryTransaction::fromType(
                            static_cast<ComplexInventoryTransaction::Type>(type)
                        );
                        if (!transaction.mTransaction) {
                            return false;
                        }
                        std::string client("\x1e\x00\x00\x01", 4);
                        client.push_back(static_cast<char>(type));
                        client.append("\x01\x00", 2);
                        if (type == 2) {
                            auto& use = static_cast<ItemUseInventoryTransaction&>(*transaction.mTransaction);
                            use.mActionType = ItemUseInventoryTransaction::ActionType::UseAsAttack;
                            use.mTriggerType = ItemUseInventoryTransaction::TriggerType::SimulationTick;
                            use.mPos.get() = BlockPos{3, 2, 5};
                            use.mFace = 255;
                            use.mSlot = -1;
                            use.mFromPos.get() = Vec3{1, 2, 3};
                            use.mClickPos.get() = Vec3{4, 5, 6};
                            use.mTargetBlockId = 64;
                            use.mClientPredictedResult = ItemUseInventoryTransaction::PredictedResult::Success;
                            use.mClientCooldownState = ItemUseInventoryTransaction::ClientCooldownState::On;
                            client.append("\x06\x02\x06\x04\x0a\xff\x01", 7);
                            client.append(8, '\0');
                            client.append(positions);
                            client.append("\x40\x01\x01", 3);
                        } else if (type == 3) {
                            auto& use = static_cast<ItemUseOnActorInventoryTransaction&>(*transaction.mTransaction);
                            use.mRuntimeId.get() = ActorRuntimeID{321};
                            use.mActionType = ItemUseOnActorInventoryTransaction::ActionType::Attack;
                            use.mSlot = -1;
                            use.mFromPos.get() = Vec3{1, 2, 3};
                            use.mHitPos.get() = Vec3{4, 5, 6};
                            client.append("\xc1\x02\x02\x01", 4);
                            client.append(8, '\0');
                            client.append(positions);
                        } else if (type == 4) {
                            auto& release = static_cast<ItemReleaseInventoryTransaction&>(*transaction.mTransaction);
                            release.mActionType = ItemReleaseInventoryTransaction::ActionType::Release;
                            release.mSlot = -1;
                            release.mFromPos.get() = Vec3{1, 2, 3};
                            client.append("\x00\x01", 2);
                            client.append(8, '\0');
                            client.append(positions.substr(0, 12));
                        }
                        BinaryStream subtype;
                        packet->write(subtype);
                        std::string converted;
                        if (packet_adapters::convertP1001TransactionFrameToP975(client, converted)
                                != packet_adapters::P1001TransactionStatus::Converted
                            || converted != std::string(1, '\x1e') + subtype.mBuffer) {
                            getSelf().getLogger().warn(
                                "MagicStar p1001 transactions status=subtype_contract_rejected type={}", type
                            );
                            return false;
                        }
                    }
                    return validateNonAirItemAdapterAbi();
                }
            }
        }
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 transactions status=native_contract_rejected");
    return false;
}

bool MagicStar::validatePlayerAuthInputAdapterAbi() {
    try {
        for (unsigned sample = 0; sample < 5; ++sample) {
            bool hasInteraction = sample > 0 && sample < 4;
            std::string client("\x90\x01", 2);
            client.append(32, '\0');
            if (sample == 0) {
                client.push_back('\0');
            } else if (sample == 1) {
                client.append("\x80\x80\x80\x80\x40", 5);
            } else if (sample == 2) {
                client.append("\x80\x80\x80\x80\xc0\x80\x80\x80\x80\x02", 10);
            } else if (sample == 3) {
                client.append("\x80\x80\x80\x80\xc0\x01", 6);
            } else {
                client.append("\x80\x80\x80\x80\x80\x80\x08", 7);
            }
            client.append("\x01\x00\x01", 3);
            client.append(8, '\0');
            client.push_back('\x01');
            client.append(12, '\0');
            if (hasInteraction) {
                client.append("\x03\x01\x00\x02\x02\x05\x00\x03\x02\x06\x04\x0a\xfe\x03\x01", 15);
                client.append(8, '\0');
                client.append(
                    "\x00\x00\x80\x3f\x00\x00\x00\x40\x00\x00\x40\x40"
                    "\x00\x00\x80\x40\x00\x00\xa0\x40\x00\x00\xc0\x40", 24
                );
                client.append("\x40\x01\x01", 3);
            }
            if (sample == 3) {
                client.push_back('\0'); // Empty unchanged block-action list.
            } else if (sample == 4) {
                client.append(8, '\0');
                client.push_back('\x01');
            }
            client.append(28, '\0');
            std::string canonical;
            auto status = packet_adapters::convertP1001PlayerAuthInputFrameToP975(client, canonical);
            if (!hasInteraction && status == packet_adapters::P1001TransactionStatus::Unchanged) {
                canonical = client;
            } else if (status != packet_adapters::P1001TransactionStatus::Converted) {
                return false;
            }
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerAuthInputPacket);
            if (!packet || packet->getId() != MinecraftPacketIds::PlayerAuthInputPacket) {
                return false;
            }
            ReadOnlyBinaryStream input(std::string_view(canonical).substr(2), false);
            if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != canonical.size() - 2) {
                getSelf().getLogger().warn("MagicStar p1001 player_input status=native_read_contract_rejected");
                return false;
            }
            auto& movement = static_cast<PlayerAuthInputPacket&>(*packet);
            if (movement.getInput(PlayerAuthInputPacket::InputData::PerformItemInteraction) != hasInteraction
                || movement.getInput(PlayerAuthInputPacket::InputData::SneakCurrentRaw) != (sample == 2)) {
                return false;
            }
            if (hasInteraction) {
                auto const* interaction = movement.mItemUseTransaction.get();
                if (!interaction || interaction->mID.get().mRawId != -2
                    || interaction->mTransaction.get().mActionType != ItemUseInventoryTransaction::ActionType::UseAsAttack
                    || interaction->mTransaction.get().mFace != 255 || interaction->mTransaction.get().mSlot != -1) {
                    return false;
                }
            }
            BinaryStream roundtrip;
            packet->write(roundtrip);
            if (roundtrip.mBuffer != std::string_view(canonical).substr(2)) {
                getSelf().getLogger().warn("MagicStar p1001 player_input status=native_write_contract_rejected");
                return false;
            }
        }
        return true;
    } catch (...) {}
    getSelf().getLogger().warn("MagicStar p1001 player_input status=native_contract_rejected");
    return false;
}

void MagicStar::noteRespawnBinding(
    NetworkIdentifier const& source, MinecraftPacketIds id, std::string_view body, SubClientId recipientSubId
) noexcept {
    if (!mRespawnBindingReady.load(std::memory_order_acquire)
        || !mMovementProbeEnabled.load(std::memory_order_acquire)
        || recipientSubId != SubClientId::PrimaryClient) { return; }
    try {
        if (id != MinecraftPacketIds::StartGame && id != MinecraftPacketIds::Respawn) { return; }
        auto identity = sessionIdentity(source);
        auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
        if (!route || route->protocol != kP1001Protocol || route->state != ProtocolRouteState::Routing) { return; }
        {
            std::scoped_lock lock(mRespawnBindingMutex);
            auto entry = mRespawnBindings.find(identity.ownerKey);
            if (entry != mRespawnBindings.end()
                && (entry->second.connectionToken != identity.connectionToken || entry->second.reported
                    || (id == MinecraftPacketIds::StartGame ? entry->second.startGame.has_value()
                                                          : entry->second.ready.has_value()))) { return; }
            if (entry == mRespawnBindings.end() && mRespawnBindings.size() >= 128) { return; }
        }
        auto decoded = readRespawnBindingSample(id, body);
        if (!decoded) { return; }
        auto const& sample = *decoded;
        // Close removes the route before taking this mutex; disable clears after publishing false.
        // Recheck inside the lock so an in-flight serializer cannot recreate cleared connection state.
        std::scoped_lock lock(mRespawnBindingMutex);
        route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
        if (!mMovementProbeEnabled.load(std::memory_order_acquire) || !route
            || route->protocol != kP1001Protocol || route->state != ProtocolRouteState::Routing) { return; }
        auto entry = mRespawnBindings.find(identity.ownerKey);
        if (entry == mRespawnBindings.end()) {
            if (mRespawnBindings.size() >= 128) { return; }
            RespawnBindingRecord record;
            record.connectionToken = identity.connectionToken;
            record.sequence = ++mRespawnBindingSequence;
            entry = mRespawnBindings.emplace(identity.ownerKey, std::move(record)).first;
        }
        auto& record = entry->second;
        if (record.connectionToken != identity.connectionToken || record.reported) { return; }
        auto& slot = id == MinecraftPacketIds::StartGame ? record.startGame : record.ready;
        if (!slot) { slot = sample; }
    } catch (...) {
        // An unavailable observation must not affect the original send or its conversion policy.
    }
}


void MagicStar::sampleRespawnBindings(Level& level) noexcept {
    if (!mRespawnBindingReady.load(std::memory_order_acquire) || !mMovementProbeEnabled.load(std::memory_order_acquire)) { return; }
    try {
        struct PendingBinding { SessionIdentity identity; RespawnBindingRecord record; };
        std::vector<PendingBinding> pending;
        {
            std::scoped_lock lock(mRespawnBindingMutex);
            for (auto const& [owner, record] : mRespawnBindings) {
                if (!record.reported && record.startGame && record.ready) {
                    pending.push_back({{owner, record.connectionToken}, record});
                }
            }
        }
        if (pending.empty()) { return; }
        level.forEachPlayer([&](Player& player) {
            if (player.getClientSubId() != SubClientId::PrimaryClient) { return true; }
            auto identity = sessionIdentity(player.getNetworkIdentifier());
            for (auto const& sample : pending) {
                if (sample.identity.ownerKey != identity.ownerKey
                    || sample.identity.connectionToken != identity.connectionToken) { continue; }
                auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
                auto session = mSessions.lookup(identity.ownerKey);
                if (!route || route->protocol != kP1001Protocol || route->state != ProtocolRouteState::Routing
                    || !session || session->connectionToken != identity.connectionToken
                    || session->protocol != kP1001Protocol || session->state != SessionState::Authenticated) { continue; }
                // Actor access is confined to this level callback, outside all probe locks.
                auto runtimeId = player.getRuntimeID().rawID;
                auto position = player.getPosition();
                std::array<float, 3> playerPosition{position.x, position.y, position.z};
                {
                    std::scoped_lock lock(mRespawnBindingMutex);
                    auto entry = mRespawnBindings.find(identity.ownerKey);
                    route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
                    session = mSessions.lookup(identity.ownerKey);
                    if (!mMovementProbeEnabled.load(std::memory_order_acquire) || entry == mRespawnBindings.end()
                        || entry->second.connectionToken != identity.connectionToken
                        || entry->second.sequence != sample.record.sequence || entry->second.reported
                        || !route || route->protocol != kP1001Protocol || route->state != ProtocolRouteState::Routing
                        || !session || session->connectionToken != identity.connectionToken
                        || session->protocol != kP1001Protocol || session->state != SessionState::Authenticated) { continue; }
                    entry->second.reported = true;
                    entry->second.startGame.reset();
                    entry->second.ready.reset();
                }
                // Fixed categories only. A tombstone prevents later Ready packets from repeating this report.
                auto const& start = *sample.record.startGame;
                auto const& ready = *sample.record.ready;
                getSelf().getLogger().info(
                    "MagicStar p1001 respawn_binding status=correlated sample={} startgame_owner_match={} "
                    "respawn_owner_zero={} respawn_owner_match={} state_ready=1 startgame_requestable={} "
                    "respawn_requestable={} player_requestable={} startgame_respawn_relation={} "
                    "startgame_player_relation={} respawn_player_relation={}",
                    sample.record.sequence, runtimeId != 0 && start.runtimeId == runtimeId,
                    ready.runtimeId == 0, runtimeId != 0 && ready.runtimeId == runtimeId,
                    bindingPositionRequestable(start.position), bindingPositionRequestable(ready.position),
                    bindingPositionRequestable(playerPosition), bindingPositionRelation(start.position, ready.position),
                    bindingPositionRelation(start.position, playerPosition), bindingPositionRelation(ready.position, playerPosition)
                );
            }
            return true;
        });
    } catch (...) {
        // Lack of a report is unobserved, not a successful binding or a reason to broaden hooks.
    }
}

void MagicStar::clearRespawnBindings() {
    std::scoped_lock lock(mRespawnBindingMutex);
    mRespawnBindings.clear();
}

void MagicStar::eraseRespawnBinding(SessionIdentity const& identity) {
    std::scoped_lock lock(mRespawnBindingMutex);
    auto entry = mRespawnBindings.find(identity.ownerKey);
    if (entry != mRespawnBindings.end() && entry->second.connectionToken == identity.connectionToken) {
        mRespawnBindings.erase(entry);
    }
}

bool MagicStar::validateRespawnBindingAbi() {
    auto rejected = [&](char const* phase, int mode) {
        getSelf().getLogger().warn("MagicStar p1001 respawn_binding status=contract_rejected phase={} mode={}", phase, mode);
        return false;
    };
    try {
        for (auto state : {0U, 1U, 2U}) {
            for (auto runtime : {std::uint64_t{0}, std::uint64_t{300}, UINT64_MAX}) {
                std::string expected("\x00\x00\xa0\x3f\x00\x00\x20\x40\x00\x00\x70\xc0", 12);
                expected.push_back(static_cast<char>(state));
                auto value = runtime;
                while (value >= 128) {
                    expected.push_back(static_cast<char>((value & 127U) | 128U));
                    value >>= 7;
                }
                expected.push_back(static_cast<char>(value));
                auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::Respawn);
                if (!packet || packet->getId() != MinecraftPacketIds::Respawn) { return rejected("factory", -1); }
                auto mode = static_cast<int>(packet->getSerializationMode());
                if (packet->getSerializationMode() != SerializationMode::ManualOnly
                    && packet->getSerializationMode() != SerializationMode::SideBySideLogOnMismatch) {
                    return rejected("mode", mode);
                }
                ReadOnlyBinaryStream input(std::string_view(expected), false);
                if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                    return rejected("read", mode);
                }
                BinaryStream first;
                BinaryStream second;
                packet->write(first);
                packet->write(second);
                if (first.mBuffer != expected || second.mBuffer != expected) { return rejected("write", mode); }
                auto decoded = readRespawnBindingSample(MinecraftPacketIds::Respawn, expected);
                if ((state == 1) != decoded.has_value()) { return rejected("parse_state", mode); }
                if (decoded && (decoded->runtimeId != runtime
                    || decoded->position != std::array<float, 3>{1.25F, 2.5F, -3.75F})) { return rejected("parse_fields", mode); }
            }
        }
        return true;
    } catch (...) { return rejected("exception", -1); }
}

bool MagicStar::validateInitialLoadingAbi() {
    int mode = -1;
    auto rejected = [&](char const* phase) {
        getSelf().getLogger().warn("MagicStar p1001 loading_end_contract status=contract_rejected phase={} mode={}", phase, mode);
        return false;
    };
    try {
        constexpr std::array<std::string_view, 3> bodies{
            std::string_view("\x04\x00", 2),
            std::string_view("\x04\x01\x00\x00\x00\x00", 6),
            std::string_view("\x04\x01\x2c\x01\x00\x00", 6),
        };
        for (auto expected : bodies) {
            auto packet = MinecraftPackets::createPacket(MinecraftPacketIds::ServerboundLoadingScreenPacket);
            if (!packet) { return rejected("factory"); }
            mode = static_cast<int>(packet->getSerializationMode());
            if (packet->getId() != MinecraftPacketIds::ServerboundLoadingScreenPacket) { return rejected("id"); }
            ReadOnlyBinaryStream input(expected, false);
            if (!packet->_read(input) || input.mHasOverflowed || input.mReadPointer != expected.size()) {
                return rejected("read");
            }
            BinaryStream first;
            BinaryStream second;
            packet->write(first);
            packet->write(second);
            if (first.mBuffer != expected || second.mBuffer != expected) { return rejected("write"); }
            getSelf().getLogger().info("MagicStar p1001 loading_end_contract status=sample_verified mode={}", mode);
        }
        return true;
    } catch (...) { return rejected("exception"); }
}

void MagicStar::observeRespawnReady(
    NetworkIdentifier const& source, Packet const& packet, SubClientId recipientSubId
) noexcept {
    if (!mRespawnBindingReady.load(std::memory_order_acquire)
        || !mMovementProbeEnabled.load(std::memory_order_acquire)
        || recipientSubId != SubClientId::PrimaryClient) { return; }
    try {
        auto identity = sessionIdentity(source);
        auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
        if (!route || route->protocol != kP1001Protocol || route->state != ProtocolRouteState::Routing) { return; }
        {
            std::scoped_lock lock(mRespawnBindingMutex);
            auto entry = mRespawnBindings.find(identity.ownerKey);
            if (entry != mRespawnBindings.end()
                && (entry->second.connectionToken != identity.connectionToken || entry->second.reported
                    || entry->second.ready.has_value())) { return; }
            if (entry == mRespawnBindings.end() && mRespawnBindings.size() >= 128) { return; }
        }
        static thread_local bool observing = false;
        if (observing || (packet.getSerializationMode() != SerializationMode::ManualOnly
                          && packet.getSerializationMode() != SerializationMode::SideBySideLogOnMismatch)) { return; }
        observing = true;
        struct ResetObservation { bool& active; ~ResetObservation() { active = false; } } reset{observing};
        BinaryStream stream;
        packet.write(stream);
        noteRespawnBinding(source, MinecraftPacketIds::Respawn, stream.mBuffer, recipientSubId);
    } catch (...) {
        // Probe failure never changes whether the original packet is forwarded.
    }
}

void MagicStar::noteMovementInput(SessionIdentity const& identity) {
    if (!mMovementProbeEnabled.load(std::memory_order_acquire)) { return; }
    try {
        auto session = mSessions.lookup(identity.ownerKey);
        if (!session || session->connectionToken != identity.connectionToken || session->protocol != kP1001Protocol
            || session->state != SessionState::Authenticated) { return; }
        (void)mMovementProbe.noteInput(identity.ownerKey, identity.connectionToken,
                                     mMovementProbeTick.load(std::memory_order_relaxed));
        // A close/disable can intervene after the authenticated lookup. Do not
        // recreate a closed probe record or replace a newer connection's metadata.
        auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
        if (!mMovementProbeEnabled.load(std::memory_order_acquire) || !route || route->protocol != kP1001Protocol
            || route->state != ProtocolRouteState::Routing) {
            mMovementProbe.erase(identity.ownerKey, identity.connectionToken);
            eraseRespawnBinding(identity);
        }
    } catch (...) {
        // Diagnostics must not change whether native input is forwarded.
        mMovementProbeEnabled.store(false, std::memory_order_release);
        mMovementProbe.clear();
        clearRespawnBindings();
    }
}

void MagicStar::sampleMovementPositions(Level& level) {
    if (!mMovementProbeEnabled.load(std::memory_order_acquire)) { return; }
    auto tick = mMovementProbeTick.fetch_add(1, std::memory_order_relaxed) + 1;
    try {
        auto pending = mMovementProbe.pending(tick);
        if (pending.empty()) { return; }
        level.forEachPlayer([&](Player& player) {
            auto identity = sessionIdentity(player.getNetworkIdentifier());
            for (auto const& sample : pending) {
                if (sample.ownerKey != identity.ownerKey || sample.connectionToken != identity.connectionToken) { continue; }
                auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
                auto session = mSessions.lookup(identity.ownerKey);
                if (!route || route->protocol != kP1001Protocol || route->state != ProtocolRouteState::Routing
                    || !session || session->connectionToken != identity.connectionToken
                    || session->state != SessionState::Authenticated) { continue; }
                auto position = player.getPosition();
                if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)
                    || std::abs(position.x) > 30000000 || std::abs(position.y) > 30000000
                    || std::abs(position.z) > 30000000) { continue; }
                if (mMovementProbe.commit(sample, tick)) {
                    // The sequence identifies only this temporary probe, never the player or network address.
                    getSelf().getLogger().info(
                        "MagicStar p1001 movement_probe status=position_sample sample={} inputs={} tick={} x={} y={} z={}",
                        sample.sequence, sample.inputs, tick, position.x, position.y, position.z
                    );
                }
            }
            return true;
        });
    } catch (...) {
        mMovementProbeEnabled.store(false, std::memory_order_release);
        mMovementProbe.clear();
        clearRespawnBindings();
        getSelf().getLogger().warn("MagicStar p1001 movement_probe status=unavailable");
    }
}

bool MagicStar::processP1001InboundFrame(NetworkIdentifier const& source, std::string& packetFrame) {
    if (!mLoginCanaryReady.load(std::memory_order_acquire)) { return true; }
    // This fixed request contains no credentials and establishes the plaintext
    // packet boundary before an owned Login may be prepared.
    if (!mInboundBoundaryObserved.load(std::memory_order_relaxed) && packetFrame.size() == 6
        && static_cast<std::uint8_t>(packetFrame[0]) == 0xc1 && packetFrame[1] == 1) {
        std::uint32_t protocol = 0;
        for (std::size_t index = 2; index < 6; ++index) {
            protocol = (protocol << 8) | static_cast<std::uint8_t>(packetFrame[index]);
        }
        if ((protocol == kCanonicalProtocol || protocol == kP1001Protocol)
            && !mInboundBoundaryObserved.exchange(true, std::memory_order_relaxed)) {
            getSelf().getLogger().info("MagicStar p1001 login canary stage=plaintext_frame_verified");
        }
    }
    auto identity = sessionIdentity(source);
    auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
    if (!route || route->protocol != kP1001Protocol) { return true; }
    if (route->state == ProtocolRouteState::Closing) { return false; }
    auto prefix = packet_adapters::inspectP1001LoginPrefix(packetFrame);
    if (prefix.status == packet_adapters::P1001LoginFrameStatus::Ready) {
        if (route->state != ProtocolRouteState::AwaitingLogin
            || !mProtocolRoutes.prepareLogin(identity.ownerKey, identity.connectionToken, kP1001Protocol)) {
            (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
            getSelf().getLogger().warn("MagicStar p1001 login canary stage=login_frame_duplicate");
            return false;
        }
        packet_adapters::prepareNativeLoginVersion(packetFrame, prefix);
        getSelf().getLogger().info("MagicStar p1001 login canary stage=login_frame_prepared protocol=1001");
        return true;
    }
    if (prefix.status != packet_adapters::P1001LoginFrameStatus::Unrelated) {
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 login canary stage=login_frame_rejected");
        return false;
    }
    if (!mChunkRequestAdapterReady.load(std::memory_order_acquire)) { return true; }
    if (route->state != ProtocolRouteState::Routing
        && packet_adapters::p1001RequestNeedsForwardedLogin(packetFrame)) {
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 chunk_requests status=before_login_rejected");
        return false;
    }
    std::string converted;
    std::size_t headerOffset = 0;
    auto header = packet_adapters::wire::readVarUInt<std::uint32_t>(packetFrame, headerOffset);
    if (header && (*header & 0x3ffU) == 144) {
        auto status = packet_adapters::convertP1001PlayerAuthInputFrameToP975(packetFrame, converted);
        if (status == packet_adapters::P1001TransactionStatus::Unchanged) {
            noteMovementInput(identity);
            return true;
        }
        if (status == packet_adapters::P1001TransactionStatus::Converted
            && mPlayerAuthInputAdapterReady.load(std::memory_order_acquire)) {
            packetFrame.swap(converted);
            noteMovementInput(identity);
            return true;
        }
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 player_input status=inbound_rejected");
        return false;
    }
    if (header && (*header & 0x3ffU) == 30) {
        if (mTransactionAdapterReady.load(std::memory_order_acquire)
            && packet_adapters::convertP1001TransactionFrameToP975(packetFrame, converted)
                   == packet_adapters::P1001TransactionStatus::Converted) {
            packetFrame.swap(converted);
            return true;
        }
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 transactions status=inbound_rejected");
        return false;
    }
    if (header && (*header & 0x3ffU) == 123) {
        auto name = packet_adapters::inspectP1001SoundName(packetFrame);
        auto sound = name && mSoundAdapterReady.load(std::memory_order_acquire)
            ? soundIdentityFromName(*name) : std::nullopt;
        if (sound && packet_adapters::convertP1001SoundFrameToP975(packetFrame, *sound, converted)
                         == packet_adapters::P1001SoundStatus::Converted) {
            packetFrame.swap(converted);
            return true;
        }
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 sound status=inbound_rejected");
        return false;
    }
    auto status = packet_adapters::convertP1001InboundPacket(packetFrame, converted);
    if (status == packet_adapters::P1001InboundStatus::Unchanged) {
        return true;
    }
    if (status == packet_adapters::P1001InboundStatus::Converted) {
        packetFrame.swap(converted);
        return true;
    }
    (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
    getSelf().getLogger().warn("MagicStar p1001 chunk_requests status=rejected reason={}", static_cast<int>(status));
    return false;
}

bool MagicStar::bindNegotiatedProtocol(SessionIdentity const& identity, int protocol) {
    ProtocolRouteInsertResult binding = ProtocolRouteInsertResult::Duplicate;
    bool failedWithException = false;
    {
        // Disable must not observe an empty map and then remove hooks beneath a new route.
        std::scoped_lock lock(mRouteAdmissionMutex);
        try {
            if (mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active) {
                binding = mProtocolRoutes.bind(identity.ownerKey, identity.connectionToken, protocol);
                if (binding == ProtocolRouteInsertResult::Inserted) {
                    auto admitted = mSessions.lookup(identity.ownerKey);
                    if (admitted && admitted->connectionToken == identity.connectionToken
                        && admitted->protocol == protocol && admitted->state == SessionState::Pending
                        && mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active) {
                        return true;
                    }
                }
            }
        } catch (...) {
            failedWithException = true;
        }
        if (binding == ProtocolRouteInsertResult::Inserted) {
            (void)mProtocolRoutes.erase(identity.ownerKey, identity.connectionToken);
        }
        (void)mSessions.erase(identity.ownerKey, identity.connectionToken);
    }
    if (failedWithException) {
        getSelf().getLogger().warn("MagicStar p1001 login canary stage=route_exception");
    }
    getSelf().getLogger().warn("MagicStar p1001 login canary stage=route_rejected");
    return false;
}

void MagicStar::rejectP1001Outbound(NetworkIdentifier const& source, SubClientId recipientSubId) {
    auto identity = sessionIdentity(source);
    (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
    (void)mSessions.markClosing(identity.ownerKey, identity.connectionToken);
    if (auto handler = ll::service::getServerNetworkHandler()) {
        handler->disconnectClient(source, recipientSubId, Connection::DisconnectFailReason::BadPacket);
    }
}

void MagicStar::recordStage(char const* stage, NetworkIdentifier const& source) {
    if (!mStageProbeReady.load(std::memory_order_acquire)) {
        return;
    }
    auto identity = sessionIdentity(source);
    auto record = mSessions.lookup(identity.ownerKey);
    if (!record.has_value() || record->connectionToken != identity.connectionToken
        || (record->protocol != kCanonicalProtocol && record->protocol != kP1001Protocol)) {
        return;
    }

    std::size_t stageIndex = 0;
    if (std::string_view(stage) == "client_to_server_handshake_handle") {
        stageIndex = 0;
    } else if (std::string_view(stage) == "server_to_client_handshake_send_call") {
        stageIndex = 1;
    } else if (std::string_view(stage) == "player_connect_event") {
        stageIndex = 2;
    } else {
        return;
    }
    auto protocolIndex = record->protocol == kP1001Protocol ? 1U : 0U;
    auto index         = stageIndex * 2U + protocolIndex;
    auto count = mStageProbeCounters[index].fetch_add(1, std::memory_order_relaxed) + 1;
    getSelf().getLogger().info(
        "MagicStar p1001 stage_probe stage={} protocol={} count={}",
        stage,
        record->protocol,
        count
    );
}

void MagicStar::recordStageDiagnostic(StageDiagnosticStage stage) {
    if (!mStageDiagnosticReady.load(std::memory_order_acquire)) {
        return;
    }

    char const* token = nullptr;
    switch (stage) {
    case StageDiagnosticStage::NativeAuthSuccessCallbackEntry:
        token = "native_auth_success_callback_entry";
        break;
    case StageDiagnosticStage::NativeLoginValidationEntry:
        token = "native_login_validation_entry";
        break;
    case StageDiagnosticStage::ServerToClientHandshakeSendCallUncorrelated:
        token = "server_to_client_handshake_send_call_uncorrelated";
        break;
    case StageDiagnosticStage::ClientToServerHandshakeHandleUncorrelated:
        token = "client_to_server_handshake_handle_uncorrelated";
        break;
    case StageDiagnosticStage::PlayerConnectEventUncorrelated:
        token = "player_connect_event_uncorrelated";
        break;
    default:
        return;
    }

    auto index = static_cast<std::size_t>(stage);
    auto count = mStageDiagnosticCounters[index].fetch_add(1, std::memory_order_relaxed) + 1;
    getSelf().getLogger().info("MagicStar stage_diagnostic stage={} count={}", token, count);
}

void MagicStar::uninstallStageDiagnosticHooks() {
    mStageDiagnosticReady.store(false, std::memory_order_release);
    if (mStageDiagnosticValidationHookInstalled && tryUnhook<StageDiagnosticValidationHook>(
            "MagicStar stage_diagnostic status=validation_unhook_failed",
            "MagicStar stage_diagnostic status=validation_unhook_exception")) {
        mStageDiagnosticValidationHookInstalled = false;
    }
    if (mStageDiagnosticAuthHookInstalled && tryUnhook<StageDiagnosticAuthHook>(
            "MagicStar stage_diagnostic status=auth_unhook_failed",
            "MagicStar stage_diagnostic status=auth_unhook_exception")) {
        mStageDiagnosticAuthHookInstalled = false;
    }
}
#endif

bool MagicStar::validateBdsImage() {
#if defined(_WIN32)
    auto& logger = getSelf().getLogger();
    std::array<wchar_t, 32768> path{};
    DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length >= path.size()) {
        logger.error("MagicStar disabled: unable to resolve BDS executable path for SHA-256 verification");
        return false;
    }

    auto hashFile = [](std::wstring const& candidate) {
        HANDLE file = CreateFileW(
            candidate.c_str(),
            GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr
        );
        if (file == INVALID_HANDLE_VALUE) {
            return false;
        }

        BCRYPT_ALG_HANDLE algorithm = nullptr;
        BCRYPT_HASH_HANDLE hash = nullptr;
        PUCHAR hashObject = nullptr;
        bool ok = false;
        do {
            if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
                break;
            }
            ULONG objectLength = 0;
            ULONG resultLength = 0;
            if (BCryptGetProperty(
                    algorithm,
                    BCRYPT_OBJECT_LENGTH,
                    reinterpret_cast<PUCHAR>(&objectLength),
                    sizeof(objectLength),
                    &resultLength,
                    0
                ) != 0
                || objectLength == 0) {
                break;
            }
            hashObject = static_cast<PUCHAR>(HeapAlloc(GetProcessHeap(), 0, objectLength));
            if (!hashObject
                || BCryptCreateHash(algorithm, &hash, hashObject, objectLength, nullptr, 0, 0) != 0) {
                break;
            }

            std::array<BYTE, 64 * 1024> buffer{};
            DWORD bytesRead = 0;
            for (;;) {
                if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &bytesRead, nullptr)) {
                    break;
                }
                if (bytesRead == 0) {
                    ok = true;
                    break;
                }
                if (BCryptHashData(hash, buffer.data(), bytesRead, 0) != 0) {
                    break;
                }
            }
            if (!ok) {
                break;
            }

            std::array<BYTE, 32> digest{};
            if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) != 0) {
                break;
            }
            char hex[65]{};
            static constexpr char digits[] = "0123456789ABCDEF";
            for (std::size_t i = 0; i < digest.size(); ++i) {
                hex[i * 2]     = digits[digest[i] >> 4];
                hex[i * 2 + 1] = digits[digest[i] & 0x0F];
            }
            ok = std::string(hex, 64) == kTargetBdsSha256;
        } while (false);

        if (hash) {
            BCryptDestroyHash(hash);
        }
        if (hashObject) {
            HeapFree(GetProcessHeap(), 0, hashObject);
        }
        if (algorithm) {
            BCryptCloseAlgorithmProvider(algorithm, 0);
        }
        CloseHandle(file);
        return ok;
    };

    std::wstring currentPath(path.data(), length);
    std::vector<std::wstring> candidates{currentPath};
    auto separator = currentPath.find_last_of(L"\\/");
    if (separator != std::wstring::npos) {
        auto directory = currentPath.substr(0, separator + 1);
        // LeviLamina's Windows preloader runs from bedrock_server_mod.exe while
        // retaining the exact official image beside it as bedrock_server.exe.bak.
        candidates.push_back(directory + L"bedrock_server.exe.bak");
        candidates.push_back(directory + L"bedrock_server.exe");
    }

    for (auto const& candidate : candidates) {
        if (hashFile(candidate)) {
            logger.info("MagicStar verified the pinned BDS SHA-256 image");
            return true;
        }
    }

    logger.error("MagicStar disabled: no loaded or sibling BDS image matches pinned SHA-256");
    return false;
#else
    getSelf().getLogger().error("MagicStar disabled: BDS executable SHA-256 verification requires Windows BCrypt");
    return false;
#endif
}

bool MagicStar::validateAbi() {
    auto& logger = getSelf().getLogger();
    auto llProtocol  = ll::getNetworkProtocolVersion();

    logger.info(
        "MagicStar ABI target: canonical_protocol={}, ll_reported_protocol={}, bds_sha256={}",
        kCanonicalProtocol,
        llProtocol,
        kTargetBdsSha256
    );

    if (llProtocol != kCanonicalProtocol) {
        logger.error(
            "MagicStar disabled: LeviLamina target protocol {} does not match canonical protocol {}",
            llProtocol,
            kCanonicalProtocol
        );
        return false;
    }

    if (sizeof(RequestNetworkSettingsPacketPayload) != sizeof(int)
        || offsetof(RequestNetworkSettingsPacketPayload, mClientNetworkVersion) != 0
        || sizeof(NetworkIdentifier) != 176) {
        logger.error("MagicStar disabled: generated network ABI layout check failed");
        return false;
    }
    return validateBdsImage();
}

bool MagicStar::installHooks() {
    // Use LL's suspension policy for code patches; it does not drain in-flight callbacks.
    auto& logger = getSelf().getLogger();
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    {
        std::scoped_lock lock(mIngressMutex);
        mLatestLoginReady.store(false, std::memory_order_release);
        mP2193LoginReady.store(false, std::memory_order_release);
        mLatestStartGameReady.store(false, std::memory_order_release);
        mP2168BootstrapReady.store(false, std::memory_order_release);
        mLatestMovementProbeEnabled.store(false, std::memory_order_release);
        mLatestMovementProbe.clear();
        mLatestPositionTick.store(0, std::memory_order_relaxed);
    }
#endif
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    mStageDiagnosticFault = StageDiagnosticFault::Unset;
    mLoginCanaryReady.store(false, std::memory_order_release);
#endif

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    const bool latest_login_requested = IsolatedLatestLoginRequested("MAGICSTAR_LATEST_P1001_LOGIN");
    const bool p2193_login_requested = IsolatedLatestLoginRequested("MAGICSTAR_LATEST_P2193_LOGIN");
    const bool latest_world_requested = latestStartGameEnvironmentEnabled();
    const bool p2168_bootstrap_requested = P2168BootstrapEnvironmentEnabled();
    bool latest_world_verified = false;
    bool p2168_bootstrap_verified = false;
#endif
    try {
        // Resolve the implementation from the public native factory: this
        // packet's named dispatcher specialization is absent in current SDKs.
        auto request = MinecraftPackets::createPacket(MinecraftPacketIds::RequestNetworkSettings);
        if (!request || request->getId() != MinecraftPacketIds::RequestNetworkSettings
            || !request->mHandler) {
            logger.error(
                "MagicStar disabled: native request dispatcher unavailable packet={} handler={}",
                static_cast<bool>(request), request && request->mHandler
            );
            return false;
        }
        auto table = *reinterpret_cast<void* const* const*>(request->mHandler);
        gRequestDispatcherTarget = reinterpret_cast<std::uintptr_t>(table[kRequestDispatcherHandleSlot]);
        if (!gRequestDispatcherTarget) {
            logger.error("MagicStar disabled: native request dispatcher target missing");
            return false;
        }
        int requestResult = RequestNetworkSettingsHook::hook();
        if (requestResult != 0) {
            logger.error("MagicStar disabled: RequestNetworkSettings hook failed ({})", requestResult);
            return false;
        }
        mRequestHookInstalled = true;

        int closeResult = ConnectionClosedHook::hook();
        if (closeResult != 0) {
            logger.error("MagicStar disabled: connection-close hook failed ({})", closeResult);
            (void)uninstallHooks();
            return false;
        }
        mConnectionClosedHookInstalled = true;

        int receiveResult = IngressReceiveHook::hook();
        if (receiveResult != 0) {
            logger.error("MagicStar disabled: ingress receive hook failed ({})", receiveResult);
            (void)uninstallHooks();
            return false;
        }
        mIngressReceiveHookInstalled = true;
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        if (latest_login_requested || p2193_login_requested) {
            static_assert(sizeof(LoginPacketPayload) == 16);
            static_assert(offsetof(LoginPacketPayload, mClientNetworkVersion) == 0);
            int loginResult = LatestLoginHook::hook();
            if (loginResult != 0) {
                logger.error("MagicStar latest_login stage=hook_failed");
                (void)uninstallHooks();
                return false;
            }
            mLatestLoginHookInstalled = true;
            if (latest_world_requested) {
                // This non-admitting diagnostic must never gate the established1001 route.
                std::array<char, 9> codecProbe{};
                auto codecProbeLength = GetEnvironmentVariableA(
                    "MAGICSTAR_P2168_START_GAME_CODEC", codecProbe.data(), static_cast<DWORD>(codecProbe.size()));
                if (codecProbeLength == 8 && std::string_view(codecProbe.data(), codecProbeLength) == "isolated") {
                    (void)validateP2168StartGameAbi();
                }
                auto initialWorldProbeLength = GetEnvironmentVariableA(
                    "MAGICSTAR_P2168_INITIAL_WORLD_CODEC", codecProbe.data(), static_cast<DWORD>(codecProbe.size()));
                if (initialWorldProbeLength == 8
                    && std::string_view(codecProbe.data(), initialWorldProbeLength) == "isolated") {
                    (void)validateP2168InitialWorldAbi();
                }
                latest_world_verified = validateLatestStartGameAbi();
                if (p2168_bootstrap_requested) {
                  p2168_bootstrap_verified = ValidateP2168BootstrapAbi();
                }
            }
            if (latest_world_requested || p2193_login_requested) {
                if ((!latest_world_verified && !p2168_bootstrap_verified && !p2193_login_requested) ||
                    LatestStartGameSendHook::hook() != 0) {
                    logger.error("MagicStar latest_start_game stage=install_rejected");
                    (void)uninstallHooks();
                    return false;
                }
                mLatestStartGameHookInstalled = true;
                if (LatestRosterBroadcastHook::hook() != 0) {
                    logger.error("MagicStar latest_player_list stage=broadcast_install_rejected");
                    (void)uninstallHooks();
                    return false;
                }
                mLatestRosterBroadcastHookInstalled = true;
            }
        }
#endif
    } catch (...) {
        logger.error("MagicStar disabled: exception while installing ABI hooks");
        (void)uninstallHooks();
        return false;
    }

    {
        std::scoped_lock lock(mIngressMutex);
        mHookLifecycle.store(NativeHookLifecycle::Active, std::memory_order_release);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        const bool shared_hooks_ready = mRequestHookInstalled &&
            mConnectionClosedHookInstalled && mIngressReceiveHookInstalled &&
            mLatestLoginHookInstalled && mLatestStartGameHookInstalled &&
            mLatestRosterBroadcastHookInstalled;
        mLatestLoginReady.store(
            latest_login_requested && mLatestLoginHookInstalled &&
                (!latest_world_requested || latest_world_verified),
            std::memory_order_release);
        mP2193LoginReady.store(shared_hooks_ready && p2193_login_requested,
                              std::memory_order_release);
        mLatestStartGameReady.store(shared_hooks_ready && latest_world_verified,
                                   std::memory_order_release);
        mP2168BootstrapReady.store(shared_hooks_ready && p2168_bootstrap_verified,
                                  std::memory_order_release);
#endif
    }
    logger.info("MagicStar F001 hooks installed: request-settings, connection-close, ingress-receive");
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    logger.info("MagicStar latest_login stage={}", mLatestLoginReady.load(std::memory_order_acquire) ? "ready" : "unavailable");
    logger.info("MagicStar latest_start_game stage={}", IsLatestWorldProtocolReady(1001) ? "ready" : "unavailable");
    logger.info("MagicStar p2193_login stage={}", IsLatestLoginProtocolReady(2193) ? "ready" : "environment_disabled");
    logger.info("MagicStar p2168_bootstrap stage={}",
                IsLatestWorldProtocolReady(2168) ? "ready" :
                (p2168_bootstrap_requested ? "contract_unavailable" : "environment_disabled"));
    bool const movementProbeRequested = latestMovementProbeEnvironmentEnabled();
    bool movementProbeReady = movementProbeRequested && mLatestLoginReady.load(std::memory_order_acquire)
        && mLatestStartGameReady.load(std::memory_order_acquire);
    if (movementProbeReady) {
        try {
            auto level = ll::service::getLevel();
            if (level) { level->forEachPlayer([](Player&) { return true; }); }
            else { movementProbeReady = false; }
        } catch (...) { movementProbeReady = false; }
    }
    mLatestMovementProbe.clear();
    mLatestPositionTick.store(0, std::memory_order_relaxed);
    mLatestMovementProbeEnabled.store(movementProbeReady, std::memory_order_release);
    if (movementProbeRequested) {
        logger.info("MagicStar p1001 movement_probe status={}", movementProbeReady ? "ready" : "prerequisite_unavailable");
    }
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    bool const wantsStartGame = startGameAdapterEnvironmentEnabled();
    bool const wantsChunkRequests = chunkRequestAdapterEnvironmentEnabled();
    bool const wantsInventory = inventoryAdapterEnvironmentEnabled();
    bool const wantsSound = soundAdapterEnvironmentEnabled();
    bool const wantsTransactions = transactionAdapterEnvironmentEnabled();
    bool const wantsPlayerAuthInput = playerAuthInputAdapterEnvironmentEnabled();
    if (!loginCanaryEnvironmentEnabled()) {
        logger.info("MagicStar p1001 login canary stage=environment_disabled");
    } else if (validateLoginCanaryAbi()) {
        int loginResult = -1;
        try {
            loginResult = LoginHook::hook();
        } catch (...) {
            logger.warn("MagicStar p1001 login canary stage=hook_exception");
        }
        if (loginResult == 0) {
            mLoginHookInstalled = true;
            logger.info("MagicStar p1001 login canary stage=hook_ready");
        } else if (loginResult != -1) {
            logger.warn("MagicStar p1001 login canary stage=hook_failed result={}", loginResult);
        }
    }

    if (wantsStartGame && mLoginHookInstalled) {
        int startGameResult = -1;
        try {
            if (validateStartGameAdapterAbi()) {
                startGameResult = P1001OutboundSendHook::hook();
            }
        } catch (...) {
            logger.warn("MagicStar p1001 start_game status=hook_exception");
        }
        if (startGameResult == 0) {
            mOutboundSendHookInstalled = true;
            mStartGameAdapterReady.store(true, std::memory_order_release);
            logger.info("MagicStar p1001 start_game status=send_hook_ready");
        } else {
            logger.warn("MagicStar p1001 start_game status=hook_unavailable");
        }
    }

    if (mLoginHookInstalled) {
        int receiveResult = -1;
        try { receiveResult = P1001InboundReceiveHook::hook(); }
        catch (...) { logger.warn("MagicStar p1001 login canary stage=receive_hook_exception"); }
        if (receiveResult == 0) {
            mInboundReceiveHookInstalled = true;
            mInboundBoundaryObserved.store(false, std::memory_order_relaxed);
            logger.info("MagicStar p1001 login canary stage=receive_hook_ready");
        } else { logger.warn("MagicStar p1001 login canary stage=receive_hook_unavailable"); }
    }
    if (wantsChunkRequests) {
        bool chunkRequestsValid = false;
        if (mInboundReceiveHookInstalled && mStartGameAdapterReady.load(std::memory_order_acquire)) {
            try { chunkRequestsValid = validateChunkRequestAdapterAbi(); }
            catch (...) { logger.warn("MagicStar p1001 chunk_requests status=contract_exception"); }
        }
        if (chunkRequestsValid) {
            mChunkRequestAdapterReady.store(true, std::memory_order_release);
            logger.info("MagicStar p1001 chunk_requests status=ready");
        } else {
            mStartGameAdapterReady.store(false, std::memory_order_release);
            logger.warn("MagicStar p1001 chunk_requests status=unavailable");
        }
    }

    if (wantsInventory) {
        bool inventoryValid = false;
        if (mStartGameAdapterReady.load(std::memory_order_acquire)) {
            try {
                inventoryValid = validateInventoryAdapterAbi();
            } catch (...) {
                logger.warn("MagicStar p1001 inventory status=hook_exception");
            }
        }
        if (inventoryValid) {
            mInventoryAdapterReady.store(true, std::memory_order_release);
        } else {
            logger.warn("MagicStar p1001 inventory status=unavailable");
        }
    }

    if (wantsSound) {
        bool soundValid = false;
        if (mStartGameAdapterReady.load(std::memory_order_acquire)
            && mChunkRequestAdapterReady.load(std::memory_order_acquire)) {
            try {
                soundValid = validateSoundAdapterAbi();
            } catch (...) {}
        }
        mSoundAdapterReady.store(soundValid, std::memory_order_release);
        if (!soundValid) {
            logger.warn("MagicStar p1001 sound status=unavailable");
        }
    }

    if (mStartGameAdapterReady.load(std::memory_order_acquire)) {
        int broadcastResult = -1;
        try {
            broadcastResult = P1001BroadcastHook::hook();
        } catch (...) {
            logger.warn("MagicStar p1001 outbound status=broadcast_hook_exception");
        }
        if (broadcastResult == 0) {
            mOutboundBroadcastHookInstalled = true;
            {
                std::scoped_lock lock(mOutboundSnapshotMutex);
                mOutboundSnapshotVerified.store(false, std::memory_order_release);
            }
            logger.info("MagicStar p1001 start_game status=ready");
            if (mInventoryAdapterReady.load(std::memory_order_acquire)) {
                logger.info("MagicStar p1001 inventory status=ready");
            }
            if (mSoundAdapterReady.load(std::memory_order_acquire)) {
                logger.info("MagicStar p1001 sound status=ready");
            }
        } else {
            mStartGameAdapterReady.store(false, std::memory_order_release);
            mInventoryAdapterReady.store(false, std::memory_order_release);
            mSoundAdapterReady.store(false, std::memory_order_release);
            logger.warn("MagicStar p1001 outbound status=broadcast_hook_unavailable");
        }
    }

    if (wantsTransactions) {
        bool transactionValid = false;
        if (mStartGameAdapterReady.load(std::memory_order_acquire)
            && mChunkRequestAdapterReady.load(std::memory_order_acquire)) {
            try {
                transactionValid = validateTransactionAdapterAbi();
            } catch (...) {}
        }
        mTransactionAdapterReady.store(transactionValid, std::memory_order_release);
        if (transactionValid) {
            logger.info("MagicStar p1001 transactions status=ready");
        } else {
            logger.warn("MagicStar p1001 transactions status=unavailable");
        }
    }

    if (wantsPlayerAuthInput) {
        bool playerInputValid = false;
        if (mTransactionAdapterReady.load(std::memory_order_acquire)) {
            playerInputValid = validatePlayerAuthInputAdapterAbi();
        }
        mPlayerAuthInputAdapterReady.store(playerInputValid, std::memory_order_release);
        logger.info("MagicStar p1001 player_input status={}", playerInputValid ? "ready" : "unavailable");
    }

    // Publish admission only after every requested adapter is installed; a partial pipeline must never forward Login.
    bool const pipelineReady = mLoginHookInstalled && mInboundReceiveHookInstalled
        && (!wantsStartGame || (mStartGameAdapterReady.load(std::memory_order_acquire)
                               && mOutboundBroadcastHookInstalled))
        && (!wantsChunkRequests || mChunkRequestAdapterReady.load(std::memory_order_acquire))
        && (!wantsInventory || mInventoryAdapterReady.load(std::memory_order_acquire))
        && (!wantsSound || mSoundAdapterReady.load(std::memory_order_acquire))
        && (!wantsTransactions || mTransactionAdapterReady.load(std::memory_order_acquire))
        && (!wantsPlayerAuthInput || mPlayerAuthInputAdapterReady.load(std::memory_order_acquire));
    mLoginCanaryReady.store(pipelineReady, std::memory_order_release);
    mMovementProbeTick.store(0, std::memory_order_relaxed);
    mMovementProbe.clear();
    clearRespawnBindings();
    bool probeReady = pipelineReady && mPlayerAuthInputAdapterReady.load(std::memory_order_acquire)
        && movementProbeEnvironmentEnabled();
    if (probeReady) {
        try {
            auto level = ll::service::getLevel();
            if (level) { level->forEachPlayer([](Player&) { return true; }); }
            else { probeReady = false; }
        } catch (...) { probeReady = false; }
    }
    mMovementProbeEnabled.store(probeReady, std::memory_order_release);
    auto bindingReady = probeReady && validateRespawnBindingAbi();
    mRespawnBindingReady.store(bindingReady, std::memory_order_release);
    auto loadingReady = probeReady && validateInitialLoadingAbi();
    if (movementProbeEnvironmentEnabled()) {
        logger.info("MagicStar p1001 respawn_binding status={}", bindingReady ? "ready" : "unavailable");
        logger.info("MagicStar p1001 loading_end_contract status={}", loadingReady ? "verified" : "unavailable");
        logger.info("MagicStar p1001 movement_probe status={}", probeReady ? "ready" : "prerequisite_unavailable");
    }
    if (pipelineReady) {
        logger.info("MagicStar p1001 login canary stage=ready");
    }

    if (stageProbeEnvironmentEnabled() && mLoginCanaryReady.load(std::memory_order_acquire)) {
        for (auto& counter : mStageProbeCounters) {
            counter.store(0, std::memory_order_relaxed);
        }
        int inboundResult = -1;
        try {
            inboundResult = StageProbeInboundHook::hook();
        } catch (...) {
            logger.warn("MagicStar p1001 stage_probe status=inbound_hook_exception");
        }
        if (inboundResult == 0) {
            mStageProbeInboundHookInstalled = true;
            logger.info("MagicStar p1001 stage_probe status=inbound_hook_ready");

            int sendResult = -1;
            try {
                sendResult = StageProbeSendHook::hook();
            } catch (...) {
                logger.warn("MagicStar p1001 stage_probe status=send_hook_exception");
            }
            if (sendResult == 0) {
                mStageProbeSendHookInstalled = true;
                logger.info("MagicStar p1001 stage_probe status=send_hook_ready");
            } else if (sendResult != -1) {
                logger.warn("MagicStar p1001 stage_probe status=send_hook_unavailable");
            }
        } else if (inboundResult != -1) {
            logger.warn("MagicStar p1001 stage_probe status=inbound_hook_failed");
        }
    } else if (stageProbeEnvironmentEnabled()) {
        logger.info("MagicStar p1001 stage_probe status=login_canary_unavailable");
    }

    if (stageDiagnosticEnvironmentEnabled()
        && stageProbeEnvironmentEnabled()
        && mLoginCanaryReady.load(std::memory_order_acquire)
        && mStageProbeInboundHookInstalled
        && mStageProbeSendHookInstalled) {
        mStageDiagnosticFault = stageDiagnosticFaultFromEnvironment();
        for (auto& counter : mStageDiagnosticCounters) {
            counter.store(0, std::memory_order_relaxed);
        }

        if (mStageDiagnosticFault == StageDiagnosticFault::Invalid) {
            logger.warn("MagicStar stage_diagnostic status=fault_rejected");
        } else if (mStageDiagnosticFault == StageDiagnosticFault::AuthHookInstallFailure) {
            logger.warn(
                "MagicStar stage_diagnostic status=fault_injected "
                "fault=auth_hook_install_failure"
            );
            logger.warn("MagicStar stage_diagnostic status=hooks_unavailable");
        } else {
            int authResult = -1;
            try {
                authResult = StageDiagnosticAuthHook::hook();
            } catch (...) {
                logger.warn("MagicStar stage_diagnostic status=auth_hook_exception");
            }
            if (authResult == 0) {
                mStageDiagnosticAuthHookInstalled = true;
                logger.info("MagicStar stage_diagnostic status=auth_hook_ready");

                if (mStageDiagnosticFault
                    == StageDiagnosticFault::ValidationHookInstallFailure) {
                    logger.warn(
                        "MagicStar stage_diagnostic status=fault_injected "
                        "fault=validation_hook_install_failure"
                    );
                    uninstallStageDiagnosticHooks();
                    logger.warn("MagicStar stage_diagnostic status=hooks_unavailable");
                } else {
                    int validationResult = -1;
                    try {
                        validationResult = StageDiagnosticValidationHook::hook();
                    } catch (...) {
                        logger.warn(
                            "MagicStar stage_diagnostic status=validation_hook_exception"
                        );
                    }
                    if (validationResult == 0) {
                        mStageDiagnosticValidationHookInstalled = true;
                        logger.info(
                            "MagicStar stage_diagnostic status=validation_hook_ready"
                        );
                    } else {
                        uninstallStageDiagnosticHooks();
                        logger.warn("MagicStar stage_diagnostic status=hooks_unavailable");
                    }
                }
            } else {
                logger.warn("MagicStar stage_diagnostic status=hooks_unavailable");
            }
        }
    }
#endif

    return true;
}

bool MagicStar::hasInstalledHooks() const {
    bool hasOwnership = mRequestHookInstalled || mConnectionClosedHookInstalled
        || mIngressReceiveHookInstalled;
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    hasOwnership = hasOwnership || mLatestLoginHookInstalled || mLatestStartGameHookInstalled || mLatestRosterBroadcastHookInstalled;
#endif
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    hasOwnership = hasOwnership || mLoginHookInstalled || mOutboundSendHookInstalled
        || mOutboundBroadcastHookInstalled || mInboundReceiveHookInstalled || mStageProbeSendHookInstalled || mStageProbeInboundHookInstalled
        || mStageDiagnosticAuthHookInstalled || mStageDiagnosticValidationHookInstalled;
#endif
    return hasOwnership;
}

bool MagicStar::uninstallHooks() {
    {
        std::scoped_lock lock(mIngressMutex);
        mHookLifecycle.store(NativeHookLifecycle::RemovalPending, std::memory_order_release);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        mLatestLoginReady.store(false, std::memory_order_release);
        mP2193LoginReady.store(false, std::memory_order_release);
        mLatestStartGameReady.store(false, std::memory_order_release);
        mP2168BootstrapReady.store(false, std::memory_order_release);
#endif
    }
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    if (mLatestRosterBroadcastHookInstalled && tryUnhook<LatestRosterBroadcastHook>(
            "MagicStar latest_player_list stage=broadcast_unhook_failed", "MagicStar latest_player_list stage=broadcast_unhook_exception")) {
        mLatestRosterBroadcastHookInstalled = false;
    }
    if (!mLatestRosterBroadcastHookInstalled && mLatestStartGameHookInstalled && tryUnhook<LatestStartGameSendHook>(
            "MagicStar latest_start_game stage=unhook_failed", "MagicStar latest_start_game stage=unhook_exception")) {
        mLatestStartGameHookInstalled = false;
    }
    if (mLatestLoginHookInstalled && tryUnhook<LatestLoginHook>(
            "MagicStar latest_login stage=unhook_failed", "MagicStar latest_login stage=unhook_exception")) {
        mLatestLoginHookInstalled = false;
    }
#endif
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    mLoginCanaryReady.store(false, std::memory_order_release);
    mInventoryAdapterReady.store(false, std::memory_order_release);
    mSoundAdapterReady.store(false, std::memory_order_release);
    mTransactionAdapterReady.store(false, std::memory_order_release);
    mPlayerAuthInputAdapterReady.store(false, std::memory_order_release);
    mMovementProbeEnabled.store(false, std::memory_order_release);
    mMovementProbe.clear();
    clearRespawnBindings();
    mChunkRequestAdapterReady.store(false, std::memory_order_release);
    mStartGameAdapterReady.store(false, std::memory_order_release);
    mStageProbeReady.store(false, std::memory_order_release);
    mStageDiagnosticReady.store(false, std::memory_order_release);
    if (mOutboundBroadcastHookInstalled && tryUnhook<P1001BroadcastHook>(
            "MagicStar p1001 outbound status=broadcast_unhook_failed", "MagicStar p1001 outbound status=broadcast_unhook_exception")) {
        mOutboundBroadcastHookInstalled = false;
    }
    if (mInboundReceiveHookInstalled && tryUnhook<P1001InboundReceiveHook>(
            "MagicStar p1001 chunk_requests status=unhook_failed",
            "MagicStar p1001 chunk_requests status=unhook_exception")) {
        mInboundReceiveHookInstalled = false;
    }
    if (mOutboundSendHookInstalled && tryUnhook<P1001OutboundSendHook>(
            "MagicStar p1001 start_game status=unhook_failed",
            "MagicStar p1001 start_game status=unhook_exception")) {
        mOutboundSendHookInstalled = false;
    }
    uninstallStageDiagnosticHooks();
    if (mStageProbeSendHookInstalled && tryUnhook<StageProbeSendHook>(
            "MagicStar p1001 stage_probe status=send_unhook_failed",
            "MagicStar p1001 stage_probe status=send_unhook_exception")) {
        mStageProbeSendHookInstalled = false;
    }
    if (mStageProbeInboundHookInstalled && tryUnhook<StageProbeInboundHook>(
            "MagicStar p1001 stage_probe status=inbound_unhook_failed",
            "MagicStar p1001 stage_probe status=inbound_unhook_exception")) {
        mStageProbeInboundHookInstalled = false;
    }
    if (mLoginHookInstalled && tryUnhook<LoginHook>(
            "MagicStar p1001 login canary stage=unhook_failed",
            "MagicStar p1001 login canary stage=unhook_exception")) {
        mLoginHookInstalled = false;
    }
#endif
    if (mIngressReceiveHookInstalled && tryUnhook<IngressReceiveHook>(
            "MagicStar ingress status=receive_unhook_failed", "MagicStar ingress status=receive_unhook_exception")) {
        mIngressReceiveHookInstalled = false;
    }
    if (mConnectionClosedHookInstalled && tryUnhook<ConnectionClosedHook>(
            "MagicStar F001 status=close_unhook_failed", "MagicStar F001 status=close_unhook_exception")) {
        mConnectionClosedHookInstalled = false;
    }
    if (mRequestHookInstalled && tryUnhook<RequestNetworkSettingsHook>(
            "MagicStar F001 status=request_unhook_failed", "MagicStar F001 status=request_unhook_exception")) {
        mRequestHookInstalled = false;
    }
    bool removed = !hasInstalledHooks();
    mHookLifecycle.store(removed ? NativeHookLifecycle::Inactive : NativeHookLifecycle::RemovalPending,
                         std::memory_order_release);
    return removed;
}

RequestDisposition MagicStar::processRequest(
    NetworkIdentifier const& source, RequestNetworkSettingsPacket const& packet
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    ,
    LatestConnectionSelection& captured
#endif
) {
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
  captured = {};
#endif
  if (mHookLifecycle.load(std::memory_order_acquire) !=
      NativeHookLifecycle::Active) {
    return RequestDisposition::PassOriginal;
  }
  int protocol = packet.mClientNetworkVersion;
  auto& logger = getSelf().getLogger();
  if (source.mType == NetworkIdentifier::Type::Invalid ||
      (source.mType == NetworkIdentifier::Type::NetherNet &&
       !source.mNetherNetId.isValid())) {
    logger.warn("MagicStar dropped unassigned network identity (protocol={})",
                protocol);
    return RequestDisposition::Drop;
  }

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
  if (mLoginCanaryReady.load(std::memory_order_acquire) &&
      mStartGameAdapterReady.load(std::memory_order_acquire) &&
      !mOutboundSnapshotVerified.load(std::memory_order_acquire)) {
    verifyOutboundSnapshot(source);
  }
#endif

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
  std::shared_ptr<BatchedNetworkPeer> latestPeer;
#endif
  try {
    // The decoded network-settings source identifies a real native connection.
    // Bind before Login arrives; do not intercept WebKey ownership to observe
    // acceptance.
    if (auto network = ll::service::getNetworkSystem()) {
      if (auto connection = network->getConnectionFromId(source)) {
        if (auto peer = connection->mBatchedPeer.lock()) {
          bindIngress(source, peer, protocol);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
          latestPeer = std::move(peer);
#endif
        }
      }
    }
  } catch (...) {
  }

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
  if (IsLatestLoginProtocolReady(protocol)) {
    if (protocol == 2193 && packet.mSenderSubId != SubClientId::PrimaryClient) {
      return RequestDisposition::NativeVersionReject;
    }
    try {
      auto identity = sessionIdentity(source);
      if (armLatestLogin(identity, latestPeer, protocol, captured)) {
        logger.info(
            "MagicStar latest_login stage=request_forward protocol={} "
            "native_protocol={}",
            protocol, kCanonicalProtocol);
        return RequestDisposition::ForwardCanonicalCanary;
      }
    } catch (...) {
    }
    RejectLatestIngressSelection(captured);
    logger.warn("MagicStar latest_login stage=request_rejected protocol={}",
                protocol);
    return RequestDisposition::NativeVersionReject;
  }
#endif

  auto descriptor = mRegistry.find(protocol);
  if (!descriptor.has_value()) {
    logger.warn("MagicStar rejected unknown protocol={}", protocol);
    // Let the native handler emit its tested VersionMismatch response. Calling
    // disconnectClient from this pre-login boundary is unsafe on the target
    // BDS.
    return RequestDisposition::PassOriginal;
  }

  logger.info("MagicStar captured protocol={} game_version={} enabled={}",
              descriptor->id, descriptor->gameVersion, descriptor->enabled);

  if (!descriptor->enabled) {
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    if (protocol == kP1001Protocol &&
        mLoginCanaryReady.load(std::memory_order_acquire)) {
      auto identity = sessionIdentity(source);
      auto result = mSessions.begin(identity.ownerKey, protocol,
                                    identity.connectionToken);
      if (result == SessionInsertResult::Inserted) {
        if (!mInboundBoundaryObserved.load(std::memory_order_relaxed)) {
          (void)mSessions.erase(identity.ownerKey, identity.connectionToken);
          return RequestDisposition::NativeVersionReject;
        }
        if (!bindNegotiatedProtocol(identity, protocol)) {
          return RequestDisposition::NativeVersionReject;
        }
        logger.info(
            "MagicStar p1001 login canary stage=request_forward protocol={}",
            protocol);
        return RequestDisposition::ForwardCanonicalCanary;
      }
      logger.warn(
          "MagicStar p1001 login canary stage=request_reject protocol={}",
          protocol);
      return RequestDisposition::NativeVersionReject;
    }
#endif
    // The native handler owns the pre-login version-mismatch teardown.
    return RequestDisposition::PassOriginal;
  }

  auto identity = sessionIdentity(source);
  auto result =
      mSessions.begin(identity.ownerKey, protocol, identity.connectionToken);
  if (result == SessionInsertResult::Duplicate) {
    logger.warn(
        "MagicStar rejected duplicate active network identity (protocol={})",
        protocol);
    return RequestDisposition::NativeVersionReject;
  }
  if (result == SessionInsertResult::CapacityExceeded) {
    logger.warn(
        "MagicStar rejected protocol={} because pending session capacity is "
        "full",
        protocol);
    return RequestDisposition::NativeVersionReject;
  }

  // The enabled protocol is already the BDS canonical protocol. No packet or
  // Ping mutation is needed in F001; the original handler continues with native
  // online auth.
  return RequestDisposition::PassOriginal;
}

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
bool MagicStar::processLogin(
    NetworkIdentifier const&                   source,
    std::shared_ptr<LoginPacket> const& packet
) {
    if (!packet) {
        getSelf().getLogger().warn("MagicStar p1001 login canary stage=login_null_drop");
        return false;
    }

    int protocol = packet->mClientNetworkVersion;
    auto identity = sessionIdentity(source);
    auto route = mProtocolRoutes.lookup(identity.ownerKey, identity.connectionToken);
    if (!route || route->protocol != kP1001Protocol) {
        return protocol != kP1001Protocol;
    }
    if (!mLoginCanaryReady.load(std::memory_order_acquire) || protocol != kCanonicalProtocol
        || route->state != ProtocolRouteState::LoginPrepared) {
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 login canary stage=protocol_pair_rejected");
        return false;
    }
    if (!mSessions.markLoginForwarded(identity.ownerKey, identity.connectionToken, kP1001Protocol)
        || !mProtocolRoutes.activate(identity.ownerKey, identity.connectionToken, kP1001Protocol)) {
        (void)mProtocolRoutes.markClosing(identity.ownerKey, identity.connectionToken);
        (void)mSessions.erase(identity.ownerKey, identity.connectionToken);
        getSelf().getLogger().warn("MagicStar p1001 login canary stage=login_drop protocol=1001");
        return false;
    }
    getSelf().getLogger().info(
        "MagicStar p1001 login canary stage=login_forward protocol=1001 native_request_present={}",
        static_cast<bool>(packet->mConnectionRequest.get())
    );
    return true;
}
#endif

bool MagicStar::enable() {
    auto lifecycle = mHookLifecycle.load(std::memory_order_acquire);
    if (lifecycle == NativeHookLifecycle::Active) {
        return true;
    }
    if (lifecycle == NativeHookLifecycle::RemovalPending) {
        getSelf().getLogger().warn("MagicStar F001 status=enable_refused_removal_pending");
        return false;
    }

    if (!validateAbi() || !installHooks()) {
        onServerStopping();
        getSelf().getLogger().error(
            "MagicStar extension disabled; BDS retains its native protocol"
        );
        return true;
    }

    auto& eventBus = ll::event::EventBus::getInstance();
    mListeners.push_back(eventBus.emplaceListener<ll::event::ServerStoppingEvent>(
        [this](ll::event::ServerStoppingEvent&) { onServerStopping(); }
    ));
    auto playerConnectListener = eventBus.emplaceListener<ll::event::PlayerConnectEvent>(
        [this](ll::event::PlayerConnectEvent& event) { onPlayerConnect(event); }
    );
    mListeners.push_back(playerConnectListener);
    mListeners.push_back(eventBus.emplaceListener<ll::event::ServerLevelTickEvent>(
        [this](ll::event::ServerLevelTickEvent& event) { onServerTick(event); }
    ));
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    if (mLatestMovementProbeEnabled.load(std::memory_order_acquire)) {
        mListeners.push_back(eventBus.emplaceListener<ll::event::PlayerAttackEvent>(
            [this](ll::event::PlayerAttackEvent& event) { observeLatestAttack(event); }
        ));
    }
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    bool stageDiagnosticPlayerConnectListenerAvailable = static_cast<bool>(playerConnectListener);
    if (mStageDiagnosticFault == StageDiagnosticFault::PlayerConnectListenerUnavailable
        && mStageDiagnosticAuthHookInstalled
        && mStageDiagnosticValidationHookInstalled
        && stageDiagnosticPlayerConnectListenerAvailable) {
        stageDiagnosticPlayerConnectListenerAvailable = false;
        getSelf().getLogger().warn(
            "MagicStar stage_diagnostic status=fault_injected "
            "fault=player_connect_listener_unavailable"
        );
    }
    if (mStageProbeInboundHookInstalled) {
        mStageProbeReady.store(true, std::memory_order_release);
        if (mStageProbeSendHookInstalled) {
            getSelf().getLogger().info("MagicStar p1001 stage_probe status=ready send_hook=ready");
        } else {
            getSelf().getLogger().info("MagicStar p1001 stage_probe status=ready send_hook=unavailable");
        }
    }
    if (mStageDiagnosticAuthHookInstalled
        && mStageDiagnosticValidationHookInstalled
        && mStageProbeInboundHookInstalled
        && mStageProbeSendHookInstalled
        && stageDiagnosticPlayerConnectListenerAvailable) {
        mStageDiagnosticReady.store(true, std::memory_order_release);
        getSelf().getLogger().info("MagicStar stage_diagnostic status=ready");
    } else if (mStageDiagnosticAuthHookInstalled
               || mStageDiagnosticValidationHookInstalled) {
        uninstallStageDiagnosticHooks();
        if (stageDiagnosticPlayerConnectListenerAvailable) {
            getSelf().getLogger().warn("MagicStar stage_diagnostic status=hooks_incomplete");
        } else {
            getSelf().getLogger().warn("MagicStar stage_diagnostic status=listener_unavailable");
        }
    }
#endif

    getSelf().getLogger().info(
        "MagicStar enabled: canonical p{}, cross-version adapters pending, Ping untouched", kCanonicalProtocol
    );
    return true;
}

bool MagicStar::disable() {
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    bool latestConnectionsActive = false;
    {
        std::scoped_lock lock(mIngressMutex);
        purgeIngressExpired();
        // A live reload must keep serving its owners. ServerStopping has already
        // revoked admission and marked retained peers Closing for the final sends.
        if (mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Active) {
            for (auto const& [peer, record] : mIngressBindings) {
                if (record.loginState != LatestLoginState::None) { latestConnectionsActive = true; break; }
            }
        }
        if (!latestConnectionsActive) {
            mHookLifecycle.store(NativeHookLifecycle::RemovalPending, std::memory_order_release);
            mLatestLoginReady.store(false, std::memory_order_release);
            mP2193LoginReady.store(false, std::memory_order_release);
            mLatestStartGameReady.store(false, std::memory_order_release);
            mP2168BootstrapReady.store(false, std::memory_order_release);
        }
    }
    if (latestConnectionsActive) {
        getSelf().getLogger().warn("MagicStar latest_login stage=disable_refused_connections_active");
        return false;
    }
#endif
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    bool connectionsActive;
    {
        std::scoped_lock lock(mRouteAdmissionMutex);
        connectionsActive = !mProtocolRoutes.empty();
        if (!connectionsActive) {
            mHookLifecycle.store(NativeHookLifecycle::RemovalPending, std::memory_order_release);
        }
    }
    if (connectionsActive) {
        getSelf().getLogger().warn("MagicStar p1001 lifecycle status=disable_refused_connections_active");
        return false;
    }
#endif
    if (!uninstallHooks()) {
        getSelf().getLogger().warn("MagicStar F001 status=disable_refused_hooks_installed");
        return false;
    }
    auto& eventBus = ll::event::EventBus::getInstance();
    for (auto listener = mListeners.begin(); listener != mListeners.end();) {
        try {
            if (!*listener || eventBus.removeListener(*listener) || !eventBus.hasListener(*listener)) {
                listener = mListeners.erase(listener);
                continue;
            }
            getSelf().getLogger().warn("MagicStar F001 status=listener_unsubscribe_failed");
        } catch (...) {
            getSelf().getLogger().warn("MagicStar F001 status=listener_unsubscribe_exception");
        }
        ++listener;
    }
    if (!mListeners.empty()) {
        mHookLifecycle.store(NativeHookLifecycle::RemovalPending, std::memory_order_release);
        return false;
    }
    onServerStopping();
    return true;
}

bool MagicStar::unload() {
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    {
        std::scoped_lock lock(mIngressMutex);
        purgeIngressExpired();
        for (auto const& [peer, record] : mIngressBindings) {
            if (record.loginState != LatestLoginState::None) { return false; }
        }
    }
#endif
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    if (!mProtocolRoutes.empty()) {
        return false;
    }
#endif
    return mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Inactive
        && !hasInstalledHooks() && mListeners.empty();
}

} // namespace magicstar

LL_REGISTER_MOD(magicstar::MagicStar, magicstar::MagicStar::getInstance());
