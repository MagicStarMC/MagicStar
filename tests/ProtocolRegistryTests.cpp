#include "MagicStar/ProtocolRegistry.h"

#include <stdexcept>

namespace magicstar::tests {

namespace {

void require(bool condition, char const* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

} // namespace

void runProtocolRegistryTests() {
    ProtocolRegistry registry;

    auto p944 = registry.find(944);
    require(p944.has_value(), "944 must be known");
    require(!p944->enabled, "944 must remain disabled in F001");
    require(p944->gameVersion == "1.26.10", "944 version label mismatch");

    auto p975 = registry.find(975);
    require(p975.has_value(), "975 must be known");
    require(p975->enabled, "975 must be enabled");
    require(registry.isEnabled(975), "975 enabled lookup failed");
    require(registry.canonicalProtocol() == 975, "canonical protocol mismatch");

    auto p1001 = registry.find(1001);
    require(p1001.has_value(), "1001 must be known");
    require(!p1001->enabled, "1001 must remain disabled in F001");

    auto p766 = registry.find(766);
    require(p766.has_value(), "766 must be an explicitly disabled version");
    require(!p766->enabled, "766 must not be enabled");

    require(!registry.find(0).has_value(), "zero must be unknown");
    require(!registry.find(-1).has_value(), "negative protocol must be unknown");
    require(!registry.find(1002).has_value(), "future protocol must be unknown");
    require(!registry.isEnabled(944), "disabled protocol reported enabled");
    require(!registry.isKnown(1002), "unknown protocol reported known");
}

} // namespace magicstar::tests
