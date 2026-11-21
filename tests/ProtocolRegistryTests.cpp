#include "MagicStar/ProtocolRegistry.h"

#include <array>
#include <stdexcept>
#include <string>

namespace magicstar::tests {

namespace {

void require(bool condition, std::string const& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

} // namespace

void runProtocolRegistryTests() {
    ProtocolRegistry registry;

    constexpr std::array<ProtocolDescriptor, 7> expectedProtocols{{
        {766, "1.21.50", false},
        {944, "1.26.10", false},
        {975, "1.26.20", false},
        {1001, "1.26.30", false},
        {2168, "1.26.40", false},
        {2193, "1.26.50", false},
        {2225, "1.26.60", true},
    }};
    require(registry.canonicalProtocol() == 2225, "canonical protocol must be 2225");
    for (auto const& expected : expectedProtocols) {
        auto protocol = std::to_string(expected.id);
        auto descriptor = registry.find(expected.id);
        require(descriptor.has_value() && registry.isKnown(expected.id), protocol + " must be known");
        require(descriptor->id == expected.id, protocol + " descriptor id mismatch");
        require(descriptor->gameVersion == expected.gameVersion, protocol + " version label mismatch");
        require(descriptor->enabled == expected.enabled && registry.isEnabled(expected.id) == expected.enabled,
                protocol + " default enablement mismatch");
    }

    for (auto unknown : {-1, 0, 1002, 2226}) {
        require(!registry.find(unknown).has_value() && !registry.isKnown(unknown) && !registry.isEnabled(unknown),
                std::to_string(unknown) + " must be unknown and disabled");
    }
}

} // namespace magicstar::tests
