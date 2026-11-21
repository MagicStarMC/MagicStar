#pragma once

#include <memory>
#include <string>

class NetworkIdentifier;

namespace magicstar::native {

struct SessionIdentity {
    std::string ownerKey;
    std::string connectionToken;
};

SessionIdentity sessionIdentity(NetworkIdentifier const& source);

#if (defined(MAGICSTAR_P1001_LOGIN_CANARY_BUILD) && MAGICSTAR_P1001_LOGIN_CANARY_BUILD) \
    || (defined(MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD) && MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD)
std::unique_ptr<NetworkIdentifier> snapshotOutboundIdentifier(NetworkIdentifier const& original);
#endif

} // namespace magicstar::native
