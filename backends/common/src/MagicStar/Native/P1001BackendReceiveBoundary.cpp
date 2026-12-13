#include "MagicStar/Native/P1001BackendReceiveBoundary.h"

#include "MagicStar/BackendProfile.h"
#include "MagicStar/Native/ItemRegistryAccess.h"
#include "MagicStar/Native/NetworkIdentity.h"
#include "ll/api/service/Bedrock.h"
#include "mc/common/SubClientId.h"
#include "mc/deps/shared_types/legacy/ContainerType.h"
#include "mc/legacy/ActorRuntimeID.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/packet/PlayerRespawnState.h"
#include "mc/network/packet/ServerboundLoadingScreenPacketType.h"
#include "mc/world/actor/player/Player.h"
#include "mc/world/containers/ContainerEnumName.h"
#include "mc/world/level/BlockSource.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/actor/ChestBlockActor.h"

static_assert(magicstar::backend::kProtocol == 1001, "Native receive boundary requires a protocol 1001 backend");

namespace magicstar::native {
namespace {

using namespace packet_adapters::p1001_backend;
static_assert(static_cast<unsigned>(MinecraftPacketIds::PlayerEquipment) == kMobEquipment);
static_assert(static_cast<unsigned>(MinecraftPacketIds::InventoryTransaction) == kInventoryTransaction);
static_assert(static_cast<unsigned>(MinecraftPacketIds::PlayerAuthInputPacket) == kPlayerAuthInput);
static_assert(static_cast<unsigned>(MinecraftPacketIds::CommandRequest) == kCommandRequest);
static_assert(static_cast<unsigned>(MinecraftPacketIds::ItemStackRequest) == kItemStackRequest);
static_assert(static_cast<unsigned>(MinecraftPacketIds::Interact) == kInteract);
static_assert(static_cast<unsigned>(MinecraftPacketIds::ContainerClose) == kContainerClose);
static_assert(static_cast<unsigned>(SharedTypes::Legacy::ContainerType::Workbench) ==
              static_cast<unsigned>(packet_adapters::P1001ContainerType::Workbench));
static_assert(static_cast<unsigned>(ContainerEnumName::CraftingInputContainer) ==
              packet_adapters::detail::kP1001WorkbenchGridContainer);
static_assert(static_cast<unsigned>(MinecraftPacketIds::Respawn) == kRespawn);
static_assert(static_cast<unsigned>(PlayerRespawnState::ReadyToSpawn) ==
              static_cast<unsigned>(packet_adapters::P1001InitialRespawnState::ReadyToSpawn));
static_assert(static_cast<unsigned>(PlayerRespawnState::ClientReadyToSpawn) ==
              static_cast<unsigned>(packet_adapters::P1001InitialRespawnState::ClientReadyToSpawn));
static_assert(static_cast<unsigned>(MinecraftPacketIds::ClientCacheStatus) == kClientCacheStatus);
static_assert(static_cast<unsigned>(MinecraftPacketIds::ResourcePacksReadyForValidation) ==
              kResourcePacksReadyForValidation);
static_assert(static_cast<unsigned>(MinecraftPacketIds::ServerboundLoadingScreenPacket) == kServerboundLoadingScreen);
static_assert(static_cast<int>(ServerboundLoadingScreenPacketType::StartLoadingScreen) ==
              static_cast<int>(packet_adapters::P1001InitialLoadingEvent::Start));
static_assert(static_cast<int>(ServerboundLoadingScreenPacketType::EndLoadingScreen) ==
              static_cast<int>(packet_adapters::P1001InitialLoadingEvent::End));

[[nodiscard]] bool RequiresInitializedPlayer(std::uint32_t packet_id) {
  switch (packet_id) {
    case kPlayerAuthInput:
    case kCommandRequest:
    case kInventoryTransaction:
    case kMobEquipment:
    case kItemStackRequest:
    case kInteract:
    case kContainerClose: return true;
    default: return false;
  }
}

[[nodiscard]] const Player* FindInitializedPlayer(
    std::uint64_t runtime_id, const SessionIdentity& identity, std::thread::id level_thread) {
  if (runtime_id == 0 || level_thread != std::this_thread::get_id()) return nullptr;
  const auto level = ll::service::getLevel();
  const auto* player = level ? level->getRuntimePlayer(ActorRuntimeID{runtime_id}) : nullptr;
  if (!player || !player->isPlayerInitialized() || player->getClientSubId() != SubClientId::PrimaryClient ||
      sessionIdentity(player->getNetworkIdentifier()) != identity) return nullptr;
  return player;
}

[[nodiscard]] const BlockSource* FindLoadedBlockSource(const Player& player, const BlockPos& position) {
  constexpr int kWorldLimit = 30'000'000;
  if (position.x < -kWorldLimit || position.x >= kWorldLimit ||
      position.z < -kWorldLimit || position.z >= kWorldLimit) return nullptr;

  const auto& blocks = player.getDimensionBlockSource();
  if (position.y < blocks.getMinHeight() || position.y >= blocks.getMaxHeight() ||
      !blocks.hasChunksAt(position, 0, true)) return nullptr;
  return &blocks;
}

[[nodiscard]] std::optional<packet_adapters::P1001ContainerBlockIdentity> ReadLoadedWorldContainer(
    const BlockSource& blocks, const BlockPos& position, const packet_adapters::P1001ExactBlockProjection& exact_blocks) {
  using Type = packet_adapters::P1001ContainerType;
  const auto& block = blocks.getBlock(position);
  const auto name = block.getTypeName();
  if (name == "minecraft:chest") {
    const auto* actor = blocks.getBlockEntity(position);
    if (!actor || static_cast<BlockActorType>(actor->mType) != BlockActorType::Chest) return std::nullopt;
    const auto& chest = static_cast<const ChestBlockActor&>(*actor);
    if (chest.mDeferredPairLoad || chest.mLargeChestPaired || chest.getContainerSize() != 27)
      return std::nullopt;
  } else if (name != "minecraft:crafting_table") {
    return std::nullopt;
  }

  const auto backend_id = static_cast<std::uint32_t>(block.mNetworkId);
  const auto client_id = exact_blocks.ProjectBlock(backend_id);
  if (!client_id) return std::nullopt;
  const auto type = name == "minecraft:chest" ? Type::Chest : Type::Workbench;
  return packet_adapters::P1001ContainerBlockIdentity{backend_id, *client_id, type};
}

}  // namespace

packet_adapters::P1001BackendDispatchStatus ReceiveP1001AuthenticatedBackendFrame(
    P1001BackendSession& session,
    const P1001ReceiveSelection& connection,
    std::thread::id level_thread,
    const P1001ReceiveCurrent& lock_current,
    std::string& frame,
    const packet_adapters::P1001ExactBlockProjection* exact_blocks) {
  using Status = packet_adapters::P1001BackendDispatchStatus;
  const auto sequence = connection.sequence;
  if (!connection.peer || sequence == 0 || connection.protocol != kClientProtocol || !lock_current) {
    return Status::Rejected;
  }
  if (frame.size() > kPrimaryIngressFrameBudget) return Status::TooLarge;
  const auto header = packet_adapters::detail::ReadP1001PrimaryIngressHeader(frame);
  if (!header) return Status::Malformed;

  try {
    if (!lock_current(connection)) return Status::Rejected;
    std::uint64_t runtime_id = 0;
    if (RequiresInitializedPlayer(header->packet_id)) {
      runtime_id = session.nativePlayerRuntimeId(sequence);
      if (!FindInitializedPlayer(runtime_id, connection.connection_identity, level_thread)) {
        return Status::Rejected;
      }
      const auto current = lock_current(connection);
      if (!current) return Status::Rejected;
      (void)session.observeNativePlayerInitialized(sequence, runtime_id);
    }

    const auto current_player = [&]() -> const Player* {
      // Release the owner guard before consulting the level.
      if (!lock_current(connection)) return nullptr;
      return FindInitializedPlayer(runtime_id, connection.connection_identity, level_thread);
    };
    packet_adapters::P1001LoadedContainerLookup lookup_container;
    if (header->packet_id == kInventoryTransaction && exact_blocks && exact_blocks->lookup) {
      lookup_container = [&](const packet_adapters::P1001BlockPosition& coordinates)
          -> std::optional<packet_adapters::P1001ContainerBlockIdentity> {
        const auto* player = current_player();
        if (!player) return std::nullopt;
        const BlockPos position{coordinates[0], coordinates[1], coordinates[2]};
        const auto* blocks = FindLoadedBlockSource(*player, position);
        return blocks ? ReadLoadedWorldContainer(*blocks, position, *exact_blocks) : std::nullopt;
      };
    }
    packet_adapters::P1001LoadedBlockLookup lookup_block;
    if (header->packet_id == kPlayerAuthInput && exact_blocks && exact_blocks->lookup) {
      lookup_block = [&](const packet_adapters::P1001BlockPosition& coordinates) -> std::optional<std::uint32_t> {
        const auto* player = current_player();
        if (!player) return std::nullopt;
        const BlockPos position{coordinates[0], coordinates[1], coordinates[2]};
        const auto* blocks = FindLoadedBlockSource(*player, position);
        if (!blocks) return std::nullopt;
        return static_cast<std::uint32_t>(blocks->getBlock(position).mNetworkId);
      };
    }

    std::unique_lock<std::mutex> commit;
    return session.forwardPrimaryIngressFrame(sequence, frame, frame, ResolveNumericItem, [&] {
      if (runtime_id != 0 &&
          !FindInitializedPlayer(runtime_id, connection.connection_identity, level_thread)) return false;
      commit = lock_current(connection);
      return commit.owns_lock();
    }, lookup_container, exact_blocks, lookup_block);
  } catch (...) {
    return Status::Rejected;
  }
}

}  // namespace magicstar::native
