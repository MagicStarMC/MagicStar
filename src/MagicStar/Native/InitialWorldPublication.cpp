#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD

#include "MagicStar/Native/NetworkIdentity.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Native/PacketSend.h"
#include "MagicStar/PacketAdapters/P1001BodyPacket.h"
#include "MagicStar/PacketAdapters/p2168_inventory_egress.h"
#include "MagicStar/PacketAdapters/p2168_item_registry.h"
#include "ll/api/mod/NativeMod.h"
#include "mc/deps/core/utility/BinaryStream.h"
#include "mc/network/MinecraftPacketIds.h"

#include <memory>
#include <string>

#include <utility>

namespace magicstar {

void MagicStar::PublishLatestPlayerConnect(
    LatestConnectionSelection const& selected,
    std::optional<AuthenticatedPlayerIdentity> player) {
  std::scoped_lock lock(mIngressMutex);
  const auto& identity = selected.connection_identity;
  if (selected.protocol != 2168 && selected.protocol != 2193) {
    // The native path can have a session before it has an ingress record.
    if (selected.sequence == 0 &&
        selected.disposition == LatestStartGameDisposition::Reject) return;
    const auto current = mIngressConnections.findIdentity(identity);
    if (current.status == IngressIdentityStatus::Collision ||
        (current.record ? current.record->sequence : 0) != selected.sequence ||
        (current.record && current.record->protocol != selected.protocol)) return;
    const auto session = mSessions.lookup(identity.ownerKey);
    if (session && session->connectionToken == identity.connectionToken &&
        (session->protocol == ProtocolRegistry::kCanonicalProtocol ||
         session->protocol == 1001) &&
        (selected.protocol == 0 || selected.protocol == session->protocol)) {
      (void)mSessions.markAuthenticated(identity.ownerKey, identity.connectionToken);
    }
    return;
  }

  if (selected.protocol == 2193 &&
      selected.disposition != LatestStartGameDisposition::Joining) return;
  auto* record = selected.protocol == 2168
      ? FindP2168RegistrySendRecord(identity, selected)
      : FindLatestLoginRecord(selected, LatestLoginState::Forwarded);
  if (!record) return;
  const auto session = mSessions.lookup(identity.ownerKey);
  if (!session) {
    // The ingress generation is still current even if its session expired.
    MarkLatestClosing(*record, selected);
    return;
  }
  if (session->protocol != selected.protocol ||
      session->connectionToken != identity.connectionToken ||
      (session->state != SessionState::LoginForwarded &&
       session->state != SessionState::Authenticated)) return;

  const auto& reserved = record->pending_start_game;
  if (!player || player->runtime_id == 0 ||
      (record->startGameForwarded && record->startGameRuntimeId != player->runtime_id) ||
      (record->authenticated_player && record->authenticated_player != player) ||
      (reserved && (reserved->cancelled || reserved->player.runtime_id != player->runtime_id))) {
    // This event already owns a BDS player, even if publication fails.
    MarkLatestClosing(*record, selected, P2168DisconnectRoute::Player);
    return;
  }

  // PlayerConnect and StartGame may arrive in either order. Each independently
  // records the native runtime ID; neither may replace the other's identity.
  if (!mSessions.markAuthenticated(identity.ownerKey, identity.connectionToken)) {
    MarkLatestClosing(*record, selected);
    return;
  }
  record->authenticated_player = std::move(player);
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

P2168InventoryDelivery MagicStar::PrepareP2168InventoryPacket(
    NetworkIdentifier const& source, Packet const& packet,
    LatestConnectionSelection const& selected, std::uint32_t packet_id,
    std::string&& native, std::string& target) {
    using Delivery = P2168InventoryDelivery;
    using Status = packet_adapters::P2168InventoryStatus;
    if (selected.item_binding) {
      const auto status = packet_adapters::ConvertP2168BoundInventory(
          packet_id, native, target, *selected.item_binding);
      return status == Status::Converted ? Delivery::kImmediate : Delivery::kRejected;
    }
    if (native.empty() || native.size() > packet_adapters::kP2168InventoryBodyBudget)
      return Delivery::kRejected;

    auto status = packet_adapters::ConvertP2168BootstrapInventory(packet_id, native, target);
    auto saved = std::make_unique<packet_adapters::P1001BodyPacket>(packet, std::move(native));
    std::shared_ptr<const packet_adapters::P2168ItemBinding> binding;
    const auto delivery = RouteP2168EarlyInventory(source, selected, status, saved, binding);
    if (delivery != Delivery::kImmediate) return delivery;
    if (binding) {
      status = packet_adapters::ConvertP2168BoundInventory(packet_id, saved->body(), target, *binding);
    }
    return status == Status::Converted ? Delivery::kImmediate : Delivery::kRejected;
}

void MagicStar::SendP2168ItemRegistry(
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& selected,
    native::PacketSend const& origin
) {
    try {
      // A single binding is published for the primary player's connection.
      if (selected.disposition != LatestStartGameDisposition::Convert ||
          recipientSubId != SubClientId::PrimaryClient ||
          packet.mSenderSubId != SubClientId::PrimaryClient) {
        rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      BinaryStream stream;
      packet.write(stream);
      packet_adapters::P2168PreparedItemRegistry prepared;
      if (packet_adapters::PrepareP2168ItemRegistry(
              stream.mBuffer, native::Sha256Lowercase, prepared) !=
          packet_adapters::P2168ItemRegistryStatus::Converted) {
        rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      packet_adapters::P1001BodyPacket registry_packet(
          packet, std::move(prepared.body));
      const auto binding = std::move(prepared.binding);
      if (!BeginP2168ItemRegistrySend(source, selected) ||
          !IsLatestConnectionCurrent(source, selected)) {
        rejectLatestStartGame(source, recipientSubId, selected);
        return;
      }
      // The native send runs without the ingress lock; publication rechecks
      // this generation.
      origin(source, registry_packet, recipientSubId);
      std::size_t flushed = 0;
      for (;;) {
        P2168InventoryBatch pending;
        if (!CommitP2168ItemRegistrySend(source, selected, binding, pending)) {
          rejectLatestStartGame(source, recipientSubId, selected);
          return;
        }
        if (pending.empty()) break;
        for (const auto& saved : pending) {
          std::string target;
          const auto status = packet_adapters::ConvertP2168BoundInventory(
              static_cast<std::uint32_t>(saved->getId()), saved->body(), target, *binding);
          if (status != packet_adapters::P2168InventoryStatus::Converted ||
              !IsLatestConnectionCurrent(source, selected)) {
            getSelf().getLogger().warn(
                "MagicStar p2168_join stage=deferred_inventory_rejected sequence={} packet_id={} bytes={} status={}",
                selected.sequence, static_cast<int>(saved->getId()), saved->body().size(), static_cast<int>(status));
            rejectLatestStartGame(source, recipientSubId, selected);
            return;
          }
          packet_adapters::P1001BodyPacket projected(*saved, std::move(target));
          origin(source, projected, recipientSubId);
          ++flushed;
        }
      }
      if (flushed) {
        getSelf().getLogger().info("MagicStar p2168_join stage=inventory_flushed sequence={} packets={}",
                                          selected.sequence, flushed);
      }
    } catch (...) {
      rejectLatestStartGame(source, recipientSubId, selected);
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
