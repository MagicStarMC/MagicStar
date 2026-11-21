#include "MagicStar/Native/NetworkIdentity.h"

#include "mc/network/NetworkIdentifier.h"

namespace magicstar::native {

SessionIdentity sessionIdentity(NetworkIdentifier const& source) {
    auto endpoint = source.getIPAndPort();
    if (source.mType == NetworkIdentifier::Type::RakNet) {
        auto const& guid = source.mGuid;
        return {
            "raknet:" + std::to_string(guid.g),
            endpoint + "#" + std::to_string(guid.systemIndex),
        };
    }

    auto serialized = source.toString();
    if (endpoint.empty()) {
        endpoint = serialized;
    }
    return {
        "type:" + std::to_string(static_cast<int>(source.mType)) + ":" + serialized,
        endpoint,
    };
}

#if (defined(MAGICSTAR_P1001_LOGIN_CANARY_BUILD) && MAGICSTAR_P1001_LOGIN_CANARY_BUILD) \
    || (defined(MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD) && MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD)
std::unique_ptr<NetworkIdentifier> snapshotOutboundIdentifier(NetworkIdentifier const& original) {
    std::unique_ptr<NetworkIdentifier> snapshot;
#if defined(MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD) && MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    snapshot = std::make_unique<NetworkIdentifier>(original);
#else
    switch (original.getType()) {
    case NetworkIdentifier::Type::RakNet:
        snapshot = std::make_unique<NetworkIdentifier>(original.getRakNetGUID());
        break;
    case NetworkIdentifier::Type::Address:
        snapshot = std::make_unique<NetworkIdentifier>(original.getSocketAddress());
        break;
    case NetworkIdentifier::Type::Address6:
        snapshot = std::make_unique<NetworkIdentifier>(original.getSocketAddress6());
        break;
    case NetworkIdentifier::Type::NetherNet:
        snapshot = std::make_unique<NetworkIdentifier>(original.mNetherNetId);
        break;
    default: break;
    }
#endif
    if (!snapshot || !snapshot->equalsTypeData(original) || snapshot->getIPAndPort() != original.getIPAndPort()) {
        return nullptr;
    }
    auto originalIdentity = sessionIdentity(original);
    auto snapshotIdentity = sessionIdentity(*snapshot);
    if (snapshotIdentity.ownerKey != originalIdentity.ownerKey
        || snapshotIdentity.connectionToken != originalIdentity.connectionToken) {
        return nullptr;
    }
    return snapshot;
}
#endif

} // namespace magicstar::native
