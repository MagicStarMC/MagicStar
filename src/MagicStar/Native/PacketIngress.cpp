#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/packet/RequestNetworkSettingsPacket.h"
#include "mc/network/packet/RequestNetworkSettingsPacketPayload.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/Native/ItemRegistryAccess.h"
#    include "MagicStar/Native/LoadedBlockAccess.h"
#    include "MagicStar/PacketAdapters/P1001AnvilDamage.h"
#    include "MagicStar/PacketAdapters/P1001InventoryTransaction.h"
#    include "MagicStar/PacketAdapters/P1001ItemStackRequest.h"
#    include "MagicStar/PacketAdapters/P2225ChunkDelivery.h"
#    include "MagicStar/PacketAdapters/P2225PlayerMovement.h"
#    include "MagicStar/PacketAdapters/P2225ResourcePacks.h"
#    include "MagicStar/PacketAdapters/login_frame.h"
#    include "MagicStar/PacketAdapters/p2168_ingress.h"
#    include "MagicStar/PacketAdapters/p2193_camera.h"
#    include "MagicStar/PacketAdapters/p2193_chat_commands.h"
#    include "MagicStar/PacketAdapters/p2193_data_driven_ui.h"
#    include "MagicStar/PacketAdapters/p2193_gameplay.h"
#    include "MagicStar/PacketAdapters/p2193_pack_controls.h"
#    include "MagicStar/PacketAdapters/p2193_player_controls.h"
#    include "MagicStar/PacketAdapters/p2193_shared_play.h"
#    include "MagicStar/PacketAdapters/p2193_world_content.h"
#    include "MagicStar/PacketAdapters/p2225_movement_requests.h"
#    include "ll/api/mod/NativeMod.h"
#    include "ll/api/service/Bedrock.h"
#    include "mc/legacy/ActorRuntimeID.h"
#    include "mc/network/packet/ServerboundLoadingScreenPacketType.h"
#    include "mc/world/actor/player/Player.h"
#    include "mc/world/level/BlockSource.h"
#    include "mc/world/level/Level.h"
#    include "mc/world/level/block/Block.h"
#endif

#include <utility>

namespace magicstar {
namespace {
constexpr int kNativeRejectProtocol = 0;
}

NetworkPeer::DataStatus native::receiveIngress(
    BatchedNetworkPeer& peer,
    std::string& outData,
    std::shared_ptr<std::chrono::steady_clock::time_point> const& timepointPtr,
    IngressReceiveOrigin const& origin
) {
  auto& plugin = MagicStar::getInstance();
  auto callback = plugin.enterNativeCallback();
  if (!callback) {
    auto status = (peer.*origin)(outData, timepointPtr);
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    if (status == NetworkPeer::DataStatus::HasData && plugin.BlocksInactiveLegacyIngress(&peer)) {
      outData.clear();
      return NetworkPeer::DataStatus::BrokenData;
    }
#endif
    return status;
  }
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
  auto captured = plugin.CaptureLatestIngressSelection(&peer);
  using Status = NetworkPeer::DataStatus;
  // A rejected frame has already been consumed by the native peer. Keep
  // reading its batch without starving other peers on a long run of drops.
  for (unsigned consumed = 0; consumed < 16; ++consumed) {
    Status status;
    try {
      status = (peer.*origin)(outData, timepointPtr);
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
    plugin.observeIngress(&peer, outData, captured);
    status = plugin.prepareLatestIngressFrame(&peer, outData, captured);
    if (status == Status::HasData) return status;
    outData.clear();
    if (status == Status::BrokenData) return status;
    if (!plugin.IsLatestLoginCurrent(captured, LatestLoginState::Forwarded)) break;
  }
  return Status::NoData;
#else
    auto status = (peer.*origin)(outData, timepointPtr);
    if (status == NetworkPeer::DataStatus::HasData) {
        plugin.observeIngress(&peer, outData);
    }
    return status;
#endif
}

void native::handleRequestSettings(
    IPacketHandlerDispatcher const* dispatcher,
    NetworkIdentifier const& source,
    NetEventCallback& callback,
    std::shared_ptr<Packet>& packet,
    RequestSettingsOrigin const& origin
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
    auto admission = plugin.enterNativeCallback();
    if (!admission) {
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        if (plugin.BlocksInactiveLegacyIngress(source)) return;
#endif
        origin(dispatcher, source, callback, packet);
        return;
    }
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
        request.mClientNetworkVersion = ProtocolRegistry::kCanonicalProtocol;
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
void native::handleLegacyLogin(
    ServerNetworkHandler& handler,
    NetworkIdentifier const& source,
    std::shared_ptr<LoginPacket> packet,
    LegacyLoginOrigin const& origin
) {
  auto& plugin = MagicStar::getInstance();
  auto callback = plugin.enterNativeCallback();
  if (!callback) {
    if (!plugin.BlocksInactiveLegacyIngress(source)) (handler.*origin)(source, std::move(packet));
    return;
  }
  LatestConnectionSelection captured;
  if (plugin.processLatestLogin(source, packet, captured)) {
    if (captured.peer &&
        !plugin.IsLatestLoginCurrent(captured, LatestLoginState::Forwarded)) {
      plugin.RejectLatestIngressSelection(captured);
      return;
    }
    try {
      (handler.*origin)(source, std::move(packet));
    } catch (...) {
      if (!captured.peer) {
        throw;
      }
      plugin.RejectLatestIngressSelection(captured);
    }
  }
}

std::optional<std::uint32_t> native::ReadLoadedPlayerBlockNetworkId(
    std::uint64_t runtimeId, const std::array<std::int32_t, 3>& coordinates) {
  auto level = ll::service::getLevel();
  if (!level) return std::nullopt;
  auto player = level->getRuntimePlayer(ActorRuntimeID{runtimeId});
  if (!player) return std::nullopt;
  auto& source = player->getDimensionBlockSource();
  const BlockPos position{coordinates[0], coordinates[1], coordinates[2]};
  if (!source.hasChunksAt(position, 0, true)) return std::nullopt;
  return static_cast<std::uint32_t>(source.getBlock(position).mNetworkId);
}

std::optional<P2193InventoryIngressSelection> MagicStar::SelectP2193InventoryIngress(
    LatestConnectionSelection const& captured, IngressRecord const& record) {
  const auto binding = record.p2193_world.itemBinding();
  const auto& player = record.authenticated_player;
  if (!binding || !player || player->runtime_id != record.startGameRuntimeId) return std::nullopt;
  const auto session = mSessions.lookup(captured.connection_identity.ownerKey);
  if (!session || session->protocol != 2193 || session->state != SessionState::Authenticated ||
      session->connectionToken != captured.connection_identity.connectionToken) return std::nullopt;
  return P2193InventoryIngressSelection{captured, binding, *player, mLatestLevelThread};
}

MagicStar::IngressRecord* MagicStar::FindCurrentP2193InventoryInputLocked(
    P2193InventoryIngressSelection const& snapshot) {
  const auto& selected = snapshot.connection;
  auto* current = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
  if (!current || !current->spawnForwarded || current->authenticated_player != snapshot.player ||
      current->p2193_world.itemBinding() != snapshot.item_binding ||
      current->startGameRuntimeId != snapshot.player.runtime_id) return nullptr;
  const auto session = mSessions.lookup(selected.connection_identity.ownerKey);
  if (!session || session->protocol != 2193 || session->state != SessionState::Authenticated ||
      session->connectionToken != selected.connection_identity.connectionToken) return nullptr;
  return current;
}

P2193PreparedInventoryIngress MagicStar::PrepareP2193InventoryIngress(
    P2193InventoryIngressSelection const& snapshot, MinecraftPacketIds id,
    std::string const& frame, std::size_t body_offset,
    packet_adapters::P2193NumericItemResolver resolve_item, packet_adapters::P2168NamedItemResolver resolve_name) {
  const auto runtime = snapshot.player.runtime_id;
  const auto& binding = snapshot.item_binding;
  const auto blockAtPlayer = [&](const std::array<std::int32_t, 3>& coordinates)
      -> std::optional<std::uint32_t> {
    // Use the authenticated player's loaded world to recover the
    // native source of any many-to-one display projection.
    if (std::this_thread::get_id() != snapshot.simulation_thread) return std::nullopt;
    {
      std::scoped_lock check(mIngressMutex);
      if (mLatestLevelThread != snapshot.simulation_thread || !FindCurrentP2193InventoryInputLocked(snapshot))
        return std::nullopt;
    }
    return native::ReadLoadedPlayerBlockNetworkId(runtime, coordinates);
  };
  const auto body = std::string_view(frame).substr(body_offset);
  std::string converted;
  using Status = packet_adapters::P2193InventoryStatus;
  Status status;
  if (id == MinecraftPacketIds::PlayerEquipment) {
    status = packet_adapters::ConvertP2193EquipmentBodyToP2225(body, converted, runtime, *binding, resolve_item);
  } else if (id == MinecraftPacketIds::ItemStackRequest) {
    status = packet_adapters::ConvertP2193StackRequestToP2225(body, converted, *binding, resolve_name);
  } else {
    const packet_adapters::P2193InteractionAccess access{*binding, resolve_item, blockAtPlayer, resolve_name};
    status = id == MinecraftPacketIds::InventoryTransaction
        ? packet_adapters::ConvertP2193TransactionToP2225(body, converted, access)
        : packet_adapters::ConvertP2193GameplayInputToP2225(body, converted, access);
  }
  P2193PreparedInventoryIngress prepared{status, {}, {}};
  if (status == Status::Converted) {
    try {
      prepared.frame = frame.substr(0, body_offset);
      prepared.frame.append(converted);
    } catch (...) {
      // The former locked path discarded stale input before assembling its
      // frame. Preserve that ordering for failures while allocating outside.
      prepared.assembly_error = std::current_exception();
    }
  }
  return prepared;
}

NetworkPeer::DataStatus MagicStar::CommitP2193InventoryIngress(
    P2193InventoryIngressSelection const& snapshot, MinecraftPacketIds id,
    P2193PreparedInventoryIngress& prepared, std::string& frame) {
  using DataStatus = NetworkPeer::DataStatus;
  using Status = packet_adapters::P2193InventoryStatus;
  std::unique_lock lock(mIngressMutex);
  auto* current = FindCurrentP2193InventoryInputLocked(snapshot);
  if (!current || prepared.status == Status::Unsupported) return DataStatus::NoData;
  if (prepared.status == Status::Converted) {
    if (prepared.assembly_error) std::rethrow_exception(prepared.assembly_error);
    frame.swap(prepared.frame);
    return DataStatus::HasData;
  }
  // Use the same unique generation that authorized this commit.
  try {
    MarkLatestClosing(*current, snapshot.connection);
  } catch (...) {}
  lock.unlock();
  // A diagnostic failure must not send the completed decision through the generic close path.
  try {
    getSelf().getLogger().info("MagicStar p2193_join stage=ingress_rejected sequence={} packet_id={}",
                               snapshot.connection.sequence, static_cast<std::uint32_t>(id));
  } catch (...) {}
  return DataStatus::BrokenData;
}

bool MagicStar::IsCurrentP2168InventoryInputLocked(
    P2168IngressSelection const& snapshot, IngressRecord const& record) {
  const auto& binding = snapshot.connection.item_binding;
  if (!snapshot.player_runtime_id || !snapshot.authenticated_player ||
      !record.startGameForwarded || record.startGameRuntimeId != *snapshot.player_runtime_id ||
      record.authenticated_player != snapshot.authenticated_player ||
      !binding || !record.p2168_inventory.ready() || record.p2168_inventory.binding() != binding)
    return false;
  const auto session = mSessions.lookup(record.identity.ownerKey);
  return session && session->state == SessionState::Authenticated &&
         session->protocol == 2168 && session->connectionToken == record.identity.connectionToken;
}

NetworkPeer::DataStatus MagicStar::PrepareP2168IngressFrame(
    P2168IngressSelection const& snapshot, std::string& frame) noexcept {
  const auto& selected = snapshot.connection;
  bool staleInventoryInteraction = false;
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
        selected.item_binding.get(), native::ResolveNumericItem,
        native::ResolveNamedItem};
    const auto& authenticatedPlayer = snapshot.authenticated_player;
    const auto boundUuid =
        authenticatedPlayer && snapshot.player_runtime_id == authenticatedPlayer->runtime_id
            ? std::optional<std::string_view>{authenticatedPlayer->uuid}
            : std::nullopt;
    const packet_adapters::P2168IngressPlayerView player{
        snapshot.player_runtime_id, snapshot.player_unique_id, boundUuid};
    packet_adapters::P2168TransactionResolvers transaction;
    transaction.item = access;
    transaction.block = [&](const std::array<std::int32_t, 3>& coordinates)
        -> std::optional<std::uint32_t> {
      // The snapshot retains no map references. World access stays on the
      // observed simulation thread and never loads a chunk for a client claim.
      if (std::this_thread::get_id() != snapshot.simulation_thread || (*header >> 10) != 0)
        return std::nullopt;
      if (player.runtimeId.value_or(0) == 0 || !boundUuid || boundUuid->empty()) {
        staleInventoryInteraction = true;
        return std::nullopt;
      }
      {
        std::scoped_lock lock(mIngressMutex);
        const auto* record = FindP2168RegistrySendRecord(selected.connection_identity, selected);
        if (mLatestLevelThread != snapshot.simulation_thread) return std::nullopt;
        if (!record || !IsCurrentP2168InventoryInputLocked(snapshot, *record)) {
          staleInventoryInteraction = true;
          return std::nullopt;
        }
      }
      return native::ReadLoadedPlayerBlockNetworkId(
          *snapshot.player_runtime_id, coordinates);
    };

    auto prepared = packet_adapters::PrepareP2168IngressPayload(
        frame, *header, offset, player, transaction);
    // Exact projection can succeed without a loaded block. An invalidated
    // inventory snapshot still cannot submit either projection.
    if (staleInventoryInteraction) return NetworkPeer::DataStatus::NoData;
    return CommitP2168IngressFrame(snapshot, packet_id, prepared, frame);
  } catch (...) {
    if (staleInventoryInteraction) return NetworkPeer::DataStatus::NoData;
    RejectLatestIngressSelection(selected);
    return NetworkPeer::DataStatus::BrokenData;
  }
}

NetworkPeer::DataStatus MagicStar::CommitP2168IngressFrame(
    P2168IngressSelection const& snapshot, std::uint32_t packet_id,
    packet_adapters::P2168PreparedIngress& prepared, std::string& frame) {
  const auto& selected = snapshot.connection;
  const auto& authenticatedPlayer = snapshot.authenticated_player;
  using Commit = packet_adapters::P2168IngressCommit;
  if (prepared.commit == Commit::Discard) return NetworkPeer::DataStatus::NoData;

  if (prepared.commit != Commit::Unaccepted) {
    std::unique_lock lock(mIngressMutex);
    auto* record = FindP2168RegistrySendRecord(selected.connection_identity, selected);
    if (prepared.commit == Commit::ConnectionService || prepared.commit == Commit::AnnouncedPlayer) {
      if (!record) return NetworkPeer::DataStatus::NoData;
      const auto session = mSessions.lookup(record->identity.ownerKey);
      if (!session || session->protocol != 2168 ||
          session->connectionToken != record->identity.connectionToken) {
        return NetworkPeer::DataStatus::NoData;
      }
      if (prepared.commit == Commit::AnnouncedPlayer) {
        // StartGame can reach the client before PlayerConnect is published.
        // BDS still decides when to accept the initialization or respawn.
        const bool samePlayer = record->startGameForwarded && snapshot.player_runtime_id &&
            record->startGameRuntimeId == *snapshot.player_runtime_id;
        const bool joiningOrAuthenticated = session->state == SessionState::LoginForwarded ||
            session->state == SessionState::Authenticated;
        return samePlayer && joiningOrAuthenticated ? NetworkPeer::DataStatus::HasData
                                                    : NetworkPeer::DataStatus::NoData;
      }
      // Disconnect belongs to the connection before a player is bound.
      if (packet_id == 5 && session->state == SessionState::LoginForwarded) {
        return NetworkPeer::DataStatus::HasData;
      }
      if (session->state == SessionState::Authenticated &&
          (packet_id == 5 || record->authenticated_player)) {
        return NetworkPeer::DataStatus::HasData;
      }
      return NetworkPeer::DataStatus::NoData;
    }

    const bool inventory = prepared.commit == Commit::BoundPlayerAndItemBinding;
    const bool animation = prepared.commit == Commit::SpawnedPlayer;
    bool forward = false;
    if (prepared.commit == Commit::CurrentBinding) {
      forward = record && (!selected.item_binding ||
          (record->p2168_inventory.ready() && record->p2168_inventory.binding() == selected.item_binding));
    } else if (inventory) {
      forward = record && (packet_id != 74 || record->startGamePlayerUniqueId == snapshot.player_unique_id) &&
                IsCurrentP2168InventoryInputLocked(snapshot, *record);
    } else if (record && snapshot.player_runtime_id && record->startGameForwarded &&
               record->startGameRuntimeId == *snapshot.player_runtime_id &&
               (!animation || (authenticatedPlayer && record->spawnForwarded)) &&
               (prepared.commit == Commit::CurrentPlayer ||
                (record->authenticated_player == authenticatedPlayer &&
                 (packet_id != 74 ||
                  record->startGamePlayerUniqueId == snapshot.player_unique_id)))) {
      const auto session = mSessions.lookup(record->identity.ownerKey);
      forward = session && session->state == SessionState::Authenticated &&
                session->protocol == 2168 &&
                session->connectionToken == record->identity.connectionToken;
    }
    if (forward) {
      if (prepared.replacement) frame.swap(*prepared.replacement);
      if (packet_id == 322 && !record->prediction_observed) {
        record->prediction_observed = true;
        lock.unlock();
        getSelf().getLogger().info("MagicStar p2168_gameplay stage=prediction_forwarded sequence={} bytes={}",
                                   selected.sequence, frame.size());
      }
      return NetworkPeer::DataStatus::HasData;
    }
    if (inventory || animation) return NetworkPeer::DataStatus::NoData;
  }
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
}

NetworkPeer::DataStatus MagicStar::PrepareP1001InputFrame(
    LatestConnectionSelection const& selected, P1001InputSnapshot const& snapshot,
    std::uint32_t header, std::string& frame) noexcept {
  using DataStatus = NetworkPeer::DataStatus;
  using TransactionStatus = packet_adapters::P2225InventoryConversionStatus;
  using InventoryStatus = packet_adapters::ItemStackRequestConversionStatus;
  using MovementStatus = packet_adapters::PlayerAuthInputConversionStatus;
  const auto packetId = header & 0x3ffU;
  const auto originalSize = frame.size();
  try {
    const auto currentRecordLocked = [&]() -> IngressRecord* {
      auto* record = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
      if (!record || mLatestStartGameReady.load(std::memory_order_acquire) != snapshot.world_ready ||
          (record->startGameForwarded ? record->startGameRuntimeId : 0) != snapshot.announced_runtime_id) {
        return nullptr;
      }
      return record;
    };
    const auto authenticatedLocked = [&](IngressRecord const& record) {
      const auto session = mSessions.lookup(record.identity.ownerKey);
      return session && session->protocol == 1001 && session->state == SessionState::Authenticated &&
             session->connectionToken == record.identity.connectionToken;
    };

    bool staleWorldSelection = false;
    bool usedWorldSession = false;
    const auto readBlock = [&](std::array<std::int32_t, 3> const& coordinates)
        -> std::optional<std::uint32_t> {
      // The loaded-block lookup belongs to the primary player's simulation thread.
      if ((header >> 10) != 0 || snapshot.announced_runtime_id == 0 ||
          std::this_thread::get_id() != snapshot.simulation_thread) return std::nullopt;
      {
        std::scoped_lock lock(mIngressMutex);
        const auto* record = currentRecordLocked();
        if (!record) {
          staleWorldSelection = true;
          return std::nullopt;
        }
        if (mLatestLevelThread != snapshot.simulation_thread || !authenticatedLocked(*record))
          return std::nullopt;
        usedWorldSession = true;
      }
      return native::ReadLoadedPlayerBlockNetworkId(snapshot.announced_runtime_id, coordinates);
    };

    auto transactionStatus = TransactionStatus::Unsupported;
    auto inventoryStatus = InventoryStatus::Unsupported;
    auto movementStatus = MovementStatus::Malformed;
    packet_adapters::P1001ItemStackRequestDiagnostics inventoryCounts;
    packet_adapters::P1001ActorInteraction interaction;
    std::string converted;
    bool accepted = false;
    bool conversionFailed = false;
    try {
      if (snapshot.world_ready && packetId == 147) {
        inventoryStatus = packet_adapters::convertP1001ItemStackRequestFrameToP2225(
            frame, converted, &inventoryCounts, native::ResolveNumericItem);
        accepted = inventoryStatus == InventoryStatus::Converted;
      } else if (snapshot.world_ready) {
        const packet_adapters::P1001TransactionResolvers resolvers{native::ResolveNumericItem, readBlock};
        if (packetId == 30 || packetId == 31) {
          transactionStatus =
              packetId == 30
                  ? packet_adapters::convertP1001InventoryTransactionFrameToP2225(frame, converted, resolvers, &interaction)
                  : packet_adapters::convertP1001MobEquipmentFrameToP2225(frame, converted, resolvers);
          accepted = transactionStatus == TransactionStatus::Converted;
        } else {
          movementStatus = packet_adapters::convertP1001PlayerAuthInputToP2225(frame, converted, resolvers);
          accepted = movementStatus == MovementStatus::Converted;
        }
      }
    } catch (...) {
      conversionFailed = true;
    }

    bool inventoryObserved = false;
    bool firstMovement = false;
    std::optional<std::uint64_t> attackTick;
    {
      std::scoped_lock lock(mIngressMutex);
      auto* record = currentRecordLocked();
      if (staleWorldSelection || !record || (usedWorldSession && !authenticatedLocked(*record))) {
        return DataStatus::NoData;
      }
      if ((packetId == 30 || packetId == 147) && record->inventoryObservations < 16) {
        ++record->inventoryObservations;
        inventoryObserved = true;
      }
      if (accepted) {
        frame.swap(converted);
        if (packetId == 144) {
          firstMovement = !record->movementFrameObserved;
          record->movementFrameObserved = true;
        }
        // Queue only scalar identity. Native actor reads belong to the attack event.
        if (interaction.runtimeId != 0 && interaction.action == 1 && record->attackObservations < 16 &&
            (header >> 10) == 0 && snapshot.announced_runtime_id != 0 &&
            mLatestMovementProbeEnabled.load(std::memory_order_acquire)) {
          attackTick = mLatestPositionTick.load(std::memory_order_relaxed);
          record->attackRuntimeId = interaction.runtimeId;
          record->attackInputTick = *attackTick;
          ++record->attackObservations;
        }
      } else {
        MarkLatestClosing(*record, selected);
      }
    }

    if (conversionFailed) return DataStatus::BrokenData;
    const auto sequence = selected.sequence;
    if (attackTick) {
      getSelf().getLogger().info(
          "MagicStar p1001 attack_probe status=input_observed connection={} target={} tick={}",
          sequence, interaction.runtimeId, *attackTick);
    }
    if (accepted && packetId == 144) noteLatestMovementInput(selected.peer.get(), sequence);
    if (inventoryObserved || (!accepted && packetId != 144)) {
      getSelf().getLogger().info(
          "MagicStar latest_inventory_request stage=ingress sequence={} "
          "packet_id={} disposition={} status={} bytes={} target_bytes={} "
          "requests={} actions={} first_action={} unsupported_action={}",
          sequence, packetId, accepted ? "converted" : "rejected",
          packetId == 30 || packetId == 31 ? static_cast<int>(transactionStatus) : static_cast<int>(inventoryStatus),
          originalSize, frame.size(), inventoryCounts.requests, inventoryCounts.actions,
          inventoryCounts.firstAction, inventoryCounts.unsupportedAction);
    }
    if (firstMovement) {
      getSelf().getLogger().info(
          "MagicStar latest_player_input stage=format_converted sequence={} "
          "count=1 bytes={} target_bytes={}", sequence, originalSize, frame.size());
    } else if (packetId == 144 && !accepted) {
      getSelf().getLogger().warn(
          "MagicStar latest_player_input stage=format_rejected sequence={} "
          "status={} bytes={}", sequence, static_cast<int>(movementStatus), originalSize);
    }
    if (!accepted) {
      getSelf().getLogger().warn(
          "MagicStar latest_login stage=frame_rejected sequence={} protocol={}", sequence, selected.protocol);
    }
    return accepted ? DataStatus::HasData : DataStatus::BrokenData;
  } catch (...) {
    RejectLatestIngressSelection(selected);
    return DataStatus::BrokenData;
  }
}

namespace {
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
} // namespace

NetworkPeer::DataStatus MagicStar::prepareLatestIngressFrame(
    BatchedNetworkPeer const* peer, std::string& frame,
    LatestConnectionSelection const& captured) noexcept {
  using DataStatus = NetworkPeer::DataStatus;
  try {
    std::uint64_t sequence = 0;
    bool accepted = false;
    bool resourceResponse = false;
    bool positionRejected = false;
    bool chunkRejected = false;
    std::uint32_t chunkPacketId = 0;
    auto chunkStatus = packet_adapters::P2225ChunkConversionStatus::Malformed;
    auto positionStatus =
        packet_adapters::PlayerMovementConversionStatus::Malformed;
    auto originalSize = frame.size();
    {
      std::unique_lock lock(mIngressMutex);
      auto* bound = mIngressConnections.findPeer(peer);
      if (!captured.peer) {
        return bound && OwnsLatestIngress(bound->protocol, bound->loginState)
                   ? DataStatus::NoData : DataStatus::HasData;
      }
      if (!bound || !IngressLedger::matches(peer, *bound, captured)) {
        // A read can finish after the captured generation has been replaced.
        return DataStatus::NoData;
      }
      auto& record = *bound;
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
                frame, prefix, ProtocolRegistry::kCanonicalProtocol);
            lock.unlock();
            getSelf().getLogger().info(
                "MagicStar latest_login stage=prepared sequence={} protocol={} "
                "native_protocol={}",
                sequence, captured.protocol, ProtocolRegistry::kCanonicalProtocol);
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
          if (record.p2193_world.biomesForwarded() && *header <= 0x3ffU) {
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
                const auto snapshot = SelectP2193InventoryIngress(captured, record);
                if (!snapshot) return DataStatus::NoData;
                lock.unlock();
                auto prepared = PrepareP2193InventoryIngress(
                    *snapshot, id, frame, offset,
                    native::ResolveNumericItem, native::ResolveNamedItem);
                return CommitP2193InventoryIngress(*snapshot, id, prepared, frame);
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
          const auto packetId = *header & 0x3ffU;
          if (packetId == 30 || packetId == 31 || packetId == 147 || packetId == 144) {
            if (!FindLatestLoginRecord(captured, LatestLoginState::Forwarded)) return DataStatus::NoData;
            const P1001InputSnapshot selected{
                record.startGameForwarded ? record.startGameRuntimeId : 0,
                mLatestLevelThread,
                mLatestStartGameReady.load(std::memory_order_acquire)};
            lock.unlock();
            return PrepareP1001InputFrame(captured, selected, *header, frame);
          }
          accepted = packetId != 1 && packetId != 193;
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
          }
        }
      }
      if (!accepted) {
        lock.unlock();
        RejectLatestIngressSelection(captured);
      }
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
#endif

} // namespace magicstar
