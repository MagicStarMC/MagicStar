#include "MagicStar/MagicStar.h"

#include "MagicStar/Native/NetworkIdentity.h"
#include "ll/api/event/player/PlayerConnectEvent.h"

namespace magicstar {

void MagicStar::onPlayerConnect(ll::event::PlayerConnectEvent& event) {
    const auto identity = native::sessionIdentity(event.networkIdentifier());
    (void)mSessions.markAuthenticated(identity.ownerKey, identity.connectionToken,
                                      ProtocolRegistry::kCanonicalProtocol);
}

} // namespace magicstar
