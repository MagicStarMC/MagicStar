#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkIdentity.h"
#include "ll/api/event/player/PlayerConnectEvent.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "mc/legacy/ActorRuntimeID.h"
#    include "mc/world/actor/player/Player.h"

#    include <utility>
#endif

namespace magicstar {

void MagicStar::onPlayerConnect(ll::event::PlayerConnectEvent& event) {
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    recordStageDiagnostic(StageDiagnosticStage::PlayerConnectEventUncorrelated);
    recordStage("player_connect_event", event.networkIdentifier());
#endif
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    const auto selected = SelectLatestConnection(event.networkIdentifier());
    std::optional<AuthenticatedPlayerIdentity> authenticatedPlayer;
    if (((UsesLegacyWorldIdentity(selected.protocol) || selected.protocol == 1001) &&
         selected.disposition == LatestStartGameDisposition::Convert) ||
        (selected.protocol == 2193 &&
         selected.disposition == LatestStartGameDisposition::Joining)) {
      const auto& player = event.self();
      if (player.getClientSubId() == SubClientId::PrimaryClient) {
        authenticatedPlayer = AuthenticatedPlayerIdentity{
            player.getUuid().asString(), player.getRuntimeID().rawID};
      }
    }
    PublishLatestPlayerConnect(selected, std::move(authenticatedPlayer));
#else
    auto identity = native::sessionIdentity(event.networkIdentifier());
    (void)mSessions.markAuthenticated(identity.ownerKey, identity.connectionToken);
#endif
}

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
void MagicStar::PublishLatestPlayerConnect(
    LatestConnectionSelection const& selected,
    std::optional<AuthenticatedPlayerIdentity> player) {
  std::scoped_lock lock(mIngressMutex);
  const auto& identity = selected.connection_identity;
  if (!UsesLegacyWorldIdentity(selected.protocol) && selected.protocol != 2193) {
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
      if (mSessions.markAuthenticated(identity.ownerKey, identity.connectionToken) &&
          selected.protocol == 1001 && current.record && player &&
          (!current.record->authenticated_player || current.record->authenticated_player == player)) {
        current.record->authenticated_player = std::move(player);
      }
    }
    return;
  }

  if (selected.protocol == 2193 &&
      selected.disposition != LatestStartGameDisposition::Joining) return;
  auto* record = selected.protocol != 2193
      ? FindLegacyWorldRecord(identity, selected)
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

  const auto announcedRuntimeId = selected.protocol == 2193
      ? record->p2193_world.startGameRuntimeId()
      : (record->startGameForwarded ? record->startGameRuntimeId : 0);
  const auto& reserved = record->pending_start_game;
  if (!player || player->runtime_id == 0 ||
      (announcedRuntimeId != 0 && announcedRuntimeId != player->runtime_id) ||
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
#endif

} // namespace magicstar
