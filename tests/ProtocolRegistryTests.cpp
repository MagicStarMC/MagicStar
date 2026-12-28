#include "MagicStar/ProtocolRegistry.h"
#include "MagicStar/Runtime/CompatibilityPolicy.h"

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

void testCompatibilityPolicy() {
    using packet_adapters::P121ReadinessBit;
    constexpr std::array legacy126{924, 944, 975, 1001, 2168, 2193, 2259};
    CompatibilityPolicy policy;
    unsigned all121 = 0;
    for (const int protocol : packet_adapters::kP121SupportedProtocols) {
        require(CompatibilityPolicy::supports(protocol) && policy.allows(protocol),
                std::to_string(protocol) + " must be allowed by default");
        all121 |= P121ReadinessBit(protocol);
    }
    require(policy.allowed121Mask() == all121, "default policy must allow every built-in 1.21 adapter");
    for (const int protocol : legacy126) {
        require(CompatibilityPolicy::supports(protocol) && policy.allows(protocol),
                std::to_string(protocol) + " must be allowed by default");
    }
    for (const int protocol : {-1, 0, 820, 925, 1002, 2225, 2226}) {
        require(!CompatibilityPolicy::supports(protocol) && !policy.allows(protocol),
                std::to_string(protocol) + " must not be treated as a legacy adapter");
    }

    for (int host : {975, 1001, 2168, 2193}) {
        require(!policy.allows(host, host) && policy.allows(2225, host) && policy.allows(712, host),
                "a backend may translate 2225 only when 2225 is not native");
        policy.disabledProtocols = {2225};
        require(!policy.allows(2225, host) && policy.allows(712, host), "host-relative adapter exclusion");
        policy.disabledProtocols.clear();
    }
    policy.disabledProtocols = {2259};
    require(!policy.allows(2259) && policy.allows(2193) && policy.allows(2168) && policy.allowed121Mask() == all121,
            "excluding 2259 alone must preserve older adapters");
    policy.disabledProtocols = {818, 2168};
    require(!policy.allows(818) && !policy.allows(2168) && policy.allows(819) && policy.allows(2193) &&
                policy.allows(2259),
            "individual exclusions must leave other adapters available");
    require(policy.allowed121Mask() == (all121 & ~P121ReadinessBit(818)),
            "individual exclusions must clear only the matching 1.21 bit");
    constexpr unsigned verified = P121ReadinessBit(818) | P121ReadinessBit(819);
    require((verified & policy.allowed121Mask()) == P121ReadinessBit(819),
            "filtering bootstrap results must preserve only verified and allowed protocols");

    policy.disabledProtocols.clear();
    require(policy.allows(818) && policy.allows(2168) && policy.allowed121Mask() == all121,
            "an empty exclusion list must restore group defaults");
    policy.enable121 = false;
    require(policy.allowed121Mask() == 0 && !policy.allows(819) && policy.allows(944) && policy.allows(2259),
            "disabling 1.21 must leave 1.26 available");
    policy.enable121 = true;
    policy.enable126 = false;
    for (const int protocol : legacy126) {
        require(!policy.allows(protocol), "disabling 1.26 must exclude " + std::to_string(protocol));
    }
    require(policy.allowed121Mask() == all121, "disabling 1.26 must leave 1.21 available");
}

} // namespace

void runProtocolRegistryTests() {
    testCompatibilityPolicy();
    ProtocolRegistry registry;

    constexpr std::array<ProtocolDescriptor, 9> expectedProtocols{{
        {766, "1.21.50", false},
        {924, "1.26.0", false},
        {944, "1.26.10", false},
        {975, "1.26.20", false},
        {1001, "1.26.30", false},
        {2168, "1.26.40", false},
        {2193, "1.26.50", false},
        {2225, "1.26.60", false},
        {2259, "1.26.70", false},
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
