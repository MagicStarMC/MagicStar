#include "MagicStar/ProtocolRegistry.h"

#include <array>

namespace magicstar {
namespace {

constexpr std::array<ProtocolDescriptor, 4> kProtocols{{
    {944, "1.26.10", false},
    {975, "1.26.20", true},
    {1001, "1.26.30", false},
    {766, "1.21.50", false},
}};

} // namespace

std::optional<ProtocolDescriptor> ProtocolRegistry::find(int protocol) const noexcept {
    for (auto const& descriptor : kProtocols) {
        if (descriptor.id == protocol) {
            return descriptor;
        }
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
