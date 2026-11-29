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

    constexpr std::array<ProtocolDescriptor, 8> expectedProtocols{{
        {766, "1.21.50", false},
        {924, "1.26.0", false},
        {944, "1.26.10", false},
        {975, "1.26.20", false},
        {1001, "1.26.30", false},
        {2168, "1.26.40", false},
        {2193, "1.26.50", false},
        {2225, "1.26.60", false},
    }};
    const auto canonical = registry.find(backend::kProtocol);
    require(registry.canonicalProtocol() == backend::kProtocol, "canonical protocol must follow the backend");
    require(canonical && canonical->id == backend::kProtocol && canonical->gameVersion == backend::kGameVersion &&
            canonical->enabled && registry.isEnabled(backend::kProtocol),
            "the current backend protocol must be known and enabled by default");
    for (auto const& expected : expectedProtocols) {
        if (expected.id == registry.canonicalProtocol()) continue;
        auto protocol = std::to_string(expected.id);
        auto descriptor = registry.find(expected.id);
        require(descriptor.has_value() && registry.isKnown(expected.id), protocol + " must be known");
        require(descriptor->id == expected.id, protocol + " descriptor id mismatch");
        require(descriptor->gameVersion == expected.gameVersion, protocol + " version label mismatch");
        require(descriptor->enabled == expected.enabled && registry.isEnabled(expected.id) == expected.enabled,
                protocol + " default enablement mismatch");
    }

    for (auto unknown : {-1, 0, 1002, 2226}) {
        if (unknown == registry.canonicalProtocol()) continue;
        require(!registry.find(unknown).has_value() && !registry.isKnown(unknown) && !registry.isEnabled(unknown),
                std::to_string(unknown) + " must be unknown and disabled");
    }
}

} // namespace magicstar::tests
