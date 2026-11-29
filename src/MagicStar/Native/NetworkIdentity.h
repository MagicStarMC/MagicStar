#pragma once

#include "MagicStar/Runtime/SessionIdentity.h"

#include <memory>

class NetworkIdentifier;

namespace magicstar::native {

using ::magicstar::SessionIdentity;

SessionIdentity sessionIdentity(NetworkIdentifier const& source);
[[nodiscard]] bool matchesSessionIdentity(NetworkIdentifier const& source, const SessionIdentity& expected);

#if (defined(MAGICSTAR_P1001_LOGIN_CANARY_BUILD) && MAGICSTAR_P1001_LOGIN_CANARY_BUILD) \
    || (defined(MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD) && MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD)
[[nodiscard]] bool matchesOutboundIdentifierSnapshot(
    NetworkIdentifier const& original, NetworkIdentifier const& snapshot);
std::unique_ptr<NetworkIdentifier> snapshotOutboundIdentifier(NetworkIdentifier const& original);
#endif

} // namespace magicstar::native
