#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD

#include "MagicStar/Native/NetworkIdentity.h"

#include <utility>

namespace magicstar {

bool MagicStar::BindLatestPlayerIdentity(
    LatestConnectionSelection const& selected,
    AuthenticatedPlayerIdentity const& player) {
  std::scoped_lock lock(mIngressMutex);
  auto* record = selected.protocol == 2168
      ? FindP2168RegistrySendRecord(selected.connection_identity, selected)
      : FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
  if (!record) return false;
  const auto session = mSessions.lookup(record->identity.ownerKey);
  const bool matching_identity = session && session->state == SessionState::Authenticated &&
      session->protocol == selected.protocol && session->connectionToken == record->identity.connectionToken &&
      player.runtime_id != 0 &&
      (!record->startGameForwarded || record->startGameRuntimeId == player.runtime_id) &&
      (!record->authenticated_player || *record->authenticated_player == player);
  if (const auto& reserved = record->pending_start_game;
      reserved && (reserved->cancelled || !matching_identity ||
                   reserved->player.runtime_id != player.runtime_id)) {
    MarkLatestClosing(*record, selected);
    return false;
  }
  if (!matching_identity) return false;
  // PlayerConnect and StartGame may arrive in either order. Each independently
  // records the native runtime ID; neither may replace the other's identity.
  record->authenticated_player = player;
  return true;
}

P2168StartGameSend MagicStar::ReserveP2168StartGame(
    NetworkIdentifier const& source, LatestConnectionSelection const& selected,
    P2168StartGameIdentity player) {
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, selected);
  if (!record) return P2168StartGameSend::Rejected;

  auto& reserved = record->pending_start_game;
  if (player.runtime_id == 0 ||
      (record->startGameForwarded &&
       (record->startGameRuntimeId != player.runtime_id ||
        record->startGamePlayerUniqueId != player.unique_id)) ||
      (record->authenticated_player && record->authenticated_player->runtime_id != player.runtime_id) ||
      (reserved && (reserved->cancelled || reserved->player != player))) {
    MarkLatestClosing(*record, selected);
    return P2168StartGameSend::Rejected;
  }
  if (reserved) return P2168StartGameSend::Coalesced;
  reserved = P2168StartGameReservation{player};
  return P2168StartGameSend::Reserved;
}

void MagicStar::CompleteP2168StartGame(
    NetworkIdentifier const& source, LatestConnectionSelection const& selected,
    P2168StartGameIdentity player) noexcept {
  try {
    const auto identity = native::sessionIdentity(source);
    std::scoped_lock lock(mIngressMutex);
    auto* exact = mIngressConnections.findExact(selected);
    if (!exact || exact->identity != identity ||
        !exact->pending_start_game || exact->pending_start_game->player != player) return;

    // Release the original reservation even if a second generation now owns
    // the same address. Publication still requires a unique retained peer.
    const auto reserved = std::exchange(exact->pending_start_game, std::nullopt);
    if (reserved->cancelled || !FindP2168RegistrySendRecord(identity, selected)) return;
    exact->startGameForwarded = true;
    exact->startGameRuntimeId = player.runtime_id;
    exact->startGamePlayerUniqueId = player.unique_id;
  } catch (...) {
  }
}

bool MagicStar::BeginP2168ItemRegistrySend(
    NetworkIdentifier const& source,
    LatestConnectionSelection const& expected) {
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  return record && record->p2168_inventory.beginRegistrySend();
}

bool MagicStar::IsP2168BootstrapAnnouncementCurrent(
    NetworkIdentifier const& source,
    LatestConnectionSelection const& expected) {
  const auto identity = native::sessionIdentity(source);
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
  const auto identity = native::sessionIdentity(source);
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
  const auto identity = native::sessionIdentity(source);
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindP2168RegistrySendRecord(identity, expected);
  return record && record->p2168_inventory.releaseBatchOrPublish(binding, pending);
}

packet_adapters::P2193WorldSendDisposition MagicStar::CommitP2193WorldPacket(
    LatestConnectionSelection const& expected, packet_adapters::P2193WorldRoute route,
    P2193WorldPublication::Selection const& selected,
    packet_adapters::P2193PreparedWorldPayload& projected) {
  using Disposition = packet_adapters::P2193WorldSendDisposition;
  std::scoped_lock lock(mIngressMutex);
  auto* record = FindLatestLoginRecord(expected, LatestLoginState::Forwarded);
  if (!record) return Disposition::Reject;
  if (projected.announcedRuntimeId && record->authenticated_player &&
      record->authenticated_player->runtime_id != *projected.announcedRuntimeId) return Disposition::Reject;

  const auto publication = record->p2193_world.commit(
      route, {record->p2193_resources.stackConfirmed(), record->startGameForwarded},
      selected, std::move(projected.itemRegistry));
  if (publication != Disposition::Forward) return publication;
  // Native send may immediately reenter for the next packet on this generation.
  if (projected.announcedRuntimeId) {
    record->startGameRuntimeId = *projected.announcedRuntimeId;
    record->startGameForwarded = true;
  } else if (route.payload == packet_adapters::P2193WorldPayload::Spawn) {
    record->spawnForwarded = true;
  }
  return Disposition::Forward;
}

} // namespace magicstar

#endif
