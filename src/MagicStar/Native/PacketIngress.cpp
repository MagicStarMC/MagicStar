#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkHookEntrypoints.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/packet/RequestNetworkSettingsPacket.h"
#include "mc/network/packet/RequestNetworkSettingsPacketPayload.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/Native/ItemRegistryAccess.h"
#    include "MagicStar/PacketAdapters/p2168_ingress.h"
#    include "MagicStar/PacketAdapters/p2193_gameplay.h"
#    include "ll/api/mod/NativeMod.h"
#    include "ll/api/service/Bedrock.h"
#    include "mc/legacy/ActorRuntimeID.h"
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

bool MagicStar::IsP2193InventoryInputCurrentLocked(P2193InventoryIngressSelection const& snapshot) {
  const auto& selected = snapshot.connection;
  const auto* current = FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
  if (!current || !current->spawnForwarded || current->authenticated_player != snapshot.player ||
      current->p2193_world.itemBinding() != snapshot.item_binding ||
      current->startGameRuntimeId != snapshot.player.runtime_id) return false;
  const auto session = mSessions.lookup(selected.connection_identity.ownerKey);
  return session && session->protocol == 2193 && session->state == SessionState::Authenticated &&
         session->connectionToken == selected.connection_identity.connectionToken;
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
      if (mLatestLevelThread != snapshot.simulation_thread || !IsP2193InventoryInputCurrentLocked(snapshot))
        return std::nullopt;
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
  if (!IsP2193InventoryInputCurrentLocked(snapshot) || prepared.status == Status::Unsupported)
    return DataStatus::NoData;
  if (prepared.status == Status::Converted) {
    if (prepared.assembly_error) std::rethrow_exception(prepared.assembly_error);
    frame.swap(prepared.frame);
    return DataStatus::HasData;
  }
  lock.unlock();
  RejectLatestIngressSelection(snapshot.connection);
  getSelf().getLogger().info("MagicStar p2193_join stage=ingress_rejected sequence={} packet_id={}",
                             snapshot.connection.sequence, static_cast<std::uint32_t>(id));
  return DataStatus::BrokenData;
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
        selected.item_binding.get(), native::ResolveNumericItem,
        native::ResolveNamedItem};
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

    const auto& authenticatedPlayer = snapshot.authenticated_player;
    const auto boundUuid =
        authenticatedPlayer && snapshot.player_runtime_id == authenticatedPlayer->runtime_id
            ? std::optional<std::string_view>{authenticatedPlayer->uuid}
            : std::nullopt;
    const packet_adapters::P2168IngressPlayerView player{
        snapshot.player_runtime_id, snapshot.player_unique_id, boundUuid};
    auto prepared = packet_adapters::PrepareP2168IngressPayload(
        frame, *header, offset, player, transaction);
    return CommitP2168IngressFrame(snapshot, packet_id, prepared, frame);
  } catch (...) {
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
    const bool same_binding = record && selected.item_binding &&
        record->p2168_inventory.ready() && record->p2168_inventory.binding() == selected.item_binding;
    bool forward = false;
    if (prepared.commit == Commit::CurrentBinding) {
      forward = record && (!selected.item_binding || same_binding);
    } else if (record && snapshot.player_runtime_id && record->startGameForwarded &&
               record->startGameRuntimeId == *snapshot.player_runtime_id &&
               (!inventory || (authenticatedPlayer && same_binding)) &&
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
#endif

} // namespace magicstar
