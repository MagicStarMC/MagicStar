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

} // namespace magicstar::native
