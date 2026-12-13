#include "MagicStar/Native/NetworkIdentity.h"

#include "mc/network/NetworkIdentifier.h"

#include <charconv>
#include <string_view>

namespace magicstar::native {

SessionIdentity sessionIdentity(NetworkIdentifier const& source) {
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    if (source.mType == NetworkIdentifier::Type::NetherNet) {
        // WebRTC can switch ICE endpoints during login. BDS addresses the peer by
        // the tagged NetworkID, while the ingress ledger checks its generation.
        auto const& id = source.mNetherNetId;
        return {"nethernet:" + std::to_string(id.index()) + ":" + id.toString(), source.toString()};
    }
#endif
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

bool matchesSessionIdentity(NetworkIdentifier const& source, const SessionIdentity& expected) {
    if (source.mType != NetworkIdentifier::Type::RakNet) return sessionIdentity(source) == expected;
    const auto& guid = source.mGuid;
    const auto sameNumber = [](std::string_view recorded, auto number) {
        char text[32];
        const auto converted = std::to_chars(text, text + sizeof(text), number);
        return recorded == std::string_view(text, static_cast<std::size_t>(converted.ptr - text));
    };
    constexpr std::string_view prefix = "raknet:";
    const std::string_view owner = expected.ownerKey;
    if (!owner.starts_with(prefix) || !sameNumber(owner.substr(prefix.size()), guid.g)) return false;
    const std::string_view token = expected.connectionToken;
    const auto separator = token.rfind('#');
    return separator != token.npos && sameNumber(token.substr(separator + 1), guid.systemIndex) &&
           token.substr(0, separator) == source.getIPAndPort();
}

#if (defined(MAGICSTAR_P1001_LOGIN_CANARY_BUILD) && MAGICSTAR_P1001_LOGIN_CANARY_BUILD) \
    || (defined(MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD) && MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD)
bool matchesOutboundIdentifierSnapshot(
    NetworkIdentifier const& original, NetworkIdentifier const& snapshot) {
    if (!snapshot.equalsTypeData(original)) return false;
    if (original.mType != NetworkIdentifier::Type::NetherNet && snapshot.getIPAndPort() != original.getIPAndPort())
        return false;
    const auto originalIdentity = sessionIdentity(original);
    const auto snapshotIdentity = sessionIdentity(snapshot);
    return originalIdentity == snapshotIdentity;
}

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
    if (!snapshot || !matchesOutboundIdentifierSnapshot(original, *snapshot)) return nullptr;
    return snapshot;
}
#endif

} // namespace magicstar::native
