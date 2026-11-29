#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/Native/ItemRegistryAccess.h"
#    include "MagicStar/Native/LegacyPacketObservation.h"
#    include "MagicStar/Native/LoadedBlockAccess.h"
#    include "MagicStar/PacketAdapters/P2168/P2168Ingress.h"
#    include "ll/api/mod/NativeMod.h"

#    include <utility>

namespace magicstar {

NetworkPeer::DataStatus MagicStar::PrepareP2168Ingress(
    IngressRecord& record, LatestConnectionSelection const& captured,
    std::shared_ptr<BatchedNetworkPeer> retained, std::string& frame,
    std::unique_lock<std::mutex> lock,
    packet_adapters::InventoryRequestObservation* observation) noexcept {
  using DataStatus = NetworkPeer::DataStatus;
  try {
    P2168IngressSelection selected;
    selected.connection.disposition = LatestStartGameDisposition::Convert;
    selected.connection.protocol = record.protocol;
    selected.connection.sequence = record.sequence;
    selected.connection.peer = std::move(retained);
    selected.connection.connection_identity = record.identity;
    if (!FindP2168RegistrySendRecord(record.identity, selected.connection)) {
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
    return PrepareP2168IngressFrame(selected, frame, observation);
  } catch (...) {
    // Capture failures still own the map lock; no record reference
    // survives the transition to unlocked conversion.
    if (lock.owns_lock()) lock.unlock();
    RejectLatestIngressSelection(captured);
    return DataStatus::BrokenData;
  }
}

bool MagicStar::IsCurrentP2168InventoryInputLocked(
    P2168IngressSelection const& snapshot, IngressRecord const& record) {
  const auto& binding = snapshot.connection.item_binding;
  if (!snapshot.player_runtime_id || !snapshot.authenticated_player ||
      !record.startGameForwarded || record.startGameRuntimeId != *snapshot.player_runtime_id ||
      record.authenticated_player != snapshot.authenticated_player ||
      !binding || !record.p2168_inventory.ready() || record.p2168_inventory.binding() != binding)
    return false;
  return mSessions.isAuthenticated(record.identity.ownerKey, record.identity.connectionToken, 2168);
}

NetworkPeer::DataStatus MagicStar::PrepareP2168IngressFrame(
    P2168IngressSelection const& snapshot, std::string& frame,
    packet_adapters::InventoryRequestObservation* observation) noexcept {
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
        frame, *header, offset, player, transaction, observation);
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
  if (prepared.commit == Commit::Discard) {
    static native::LegacyPacketObservation observation;
    if (packet_adapters::IsLegacySourceOnlyRequest(packet_id) ||
        packet_adapters::IsLegacyOptionalRequest(packet_id))
      observation.note(getSelf(), 2168, packet_id, "request_discarded");
    return NetworkPeer::DataStatus::NoData;
  }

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
    const bool spawned = prepared.commit == Commit::SpawnedPlayer;
    bool forward = false;
    if (prepared.commit == Commit::CurrentBinding) {
      forward = record && (!selected.item_binding ||
          (record->p2168_inventory.ready() && record->p2168_inventory.binding() == selected.item_binding));
    } else if (inventory) {
      forward = record && (packet_id != 74 || record->startGamePlayerUniqueId == snapshot.player_unique_id) &&
                IsCurrentP2168InventoryInputLocked(snapshot, *record);
    } else if (record && snapshot.player_runtime_id && record->startGameForwarded &&
               record->startGameRuntimeId == *snapshot.player_runtime_id &&
               (!spawned || (authenticatedPlayer && record->spawnForwarded)) &&
               (prepared.commit == Commit::CurrentPlayer ||
                (record->authenticated_player == authenticatedPlayer &&
                 (packet_id != 74 ||
                  record->startGamePlayerUniqueId == snapshot.player_unique_id)))) {
      forward = mSessions.isAuthenticated(record->identity.ownerKey, record->identity.connectionToken, 2168);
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
    if (inventory || spawned) return NetworkPeer::DataStatus::NoData;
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

} // namespace magicstar
#endif
