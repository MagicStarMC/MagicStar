#include "MagicStar/ProtocolRegistry.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/Runtime/P120Protocol.h"

#include <array>

namespace magicstar {
namespace {

constexpr std::array<ProtocolDescriptor, 8> kKnownProtocols{{
    {924, "1.26.0", false},
    {944, "1.26.10", false},
    {975, "1.26.20", false},
    {1001, "1.26.30", false},
    {2168, "1.26.40", false},
    {2193, "1.26.50", false},
    {2225, "1.26.60", false},
    {2259, "1.26.70", false},
}};

} // namespace

std::optional<ProtocolDescriptor> ProtocolRegistry::find(int protocol) const noexcept {
    if (protocol == kCanonicalProtocol) {
        return ProtocolDescriptor{kCanonicalProtocol, backend::kGameVersion, true};
    }
    if (auto version = P120GameVersion(protocol); !version.empty())
        return ProtocolDescriptor{protocol, version, false};
    for (auto const& descriptor : kKnownProtocols) {
        if (descriptor.id == protocol) {
            return descriptor;
        }
    }
    if (const auto* release = packet_adapters::FindP121Release(protocol)) {
        return ProtocolDescriptor{release->protocol, release->gameVersion, false};
    }
    return std::nullopt;
}

bool ProtocolRegistry::isKnown(int protocol) const noexcept {
    return find(protocol).has_value();
}

bool ProtocolRegistry::isEnabled(int protocol) const noexcept {
    auto descriptor = find(protocol);
    return descriptor.has_value() && descriptor->enabled;
}

} // namespace magicstar
