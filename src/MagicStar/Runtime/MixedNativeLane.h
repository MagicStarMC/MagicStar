#pragma once

#include "MagicStar/Runtime/P120Protocol.h"
#include "MagicStar/Runtime/CompatibilityPolicy.h"

#include <array>
#include <optional>

namespace magicstar {

enum class MixedNativeLane { Other, RakNet, NetherNet };
enum class MixedNativeWitness {
    EmbeddedRegistry, ExternalRegistry, P975Inventory, P1001StartGame, P2168World, JoiningWorld, ModernBootstrap
};
enum class MixedNativeProtocolClass { Unknown, BdsOwned, PendingAdapter, CheckedPrototype };

struct MixedNativeRoute {
    int protocol;
    MixedNativeLane lane;
    MixedNativeWitness witness;
    std::optional<MixedNativeLane> alternate{};

    [[nodiscard]] constexpr bool accepts(MixedNativeLane actual) const noexcept {
        return actual == lane || alternate == actual;
    }
};

// Transport selection is independent of adapter readiness and native authentication.
// Only the P944 family with a separate ItemRegistry uses its publication tickets.
inline constexpr auto kMixedNativeRoutes = [] {
    using Lane = MixedNativeLane;
    using Witness = MixedNativeWitness;
    constexpr std::array modern{
        MixedNativeRoute{924, Lane::RakNet, Witness::ExternalRegistry},
        MixedNativeRoute{944, Lane::RakNet, Witness::ExternalRegistry},
        MixedNativeRoute{975, Lane::RakNet, Witness::P975Inventory},
        MixedNativeRoute{1001, Lane::RakNet, Witness::P1001StartGame},
        MixedNativeRoute{2168, Lane::RakNet, Witness::P2168World},
        // 26.50-26.52 can negotiate either transport on the same server address.
        MixedNativeRoute{2193, Lane::RakNet, Witness::JoiningWorld, Lane::NetherNet},
        MixedNativeRoute{2259, Lane::NetherNet, Witness::ModernBootstrap},
    };
    std::array<MixedNativeRoute, kP120Protocols.size() + packet_adapters::kP121SupportedProtocols.size() + modern.size()> routes{};
    std::size_t index = 0;
    for (const int protocol : kP120Protocols)
        routes[index++] = {protocol, Lane::RakNet, Witness::EmbeddedRegistry};
    for (const int protocol : packet_adapters::kP121SupportedProtocols) {
        routes[index++] = {protocol, Lane::RakNet, packet_adapters::P121EmbedsItemRegistry(protocol)
            ? Witness::EmbeddedRegistry : Witness::ExternalRegistry};
    }
    for (const auto& route : modern) routes[index++] = route;
    return routes;
}();

[[nodiscard]] constexpr const MixedNativeRoute* FindMixedNativeRoute(int protocol) noexcept {
    for (const auto& route : kMixedNativeRoutes) if (route.protocol == protocol) return &route;
    return nullptr;
}

[[nodiscard]] constexpr MixedNativeProtocolClass ClassifyMixedNativeProtocol(int protocol) noexcept {
    if (protocol == 2225) return MixedNativeProtocolClass::BdsOwned; // Pinned 26.60 backend.
    if (FindMixedNativeRoute(protocol)) return MixedNativeProtocolClass::CheckedPrototype;
    return CompatibilityPolicy::supports(protocol) ? MixedNativeProtocolClass::PendingAdapter :
                                                     MixedNativeProtocolClass::Unknown;
}

[[nodiscard]] constexpr bool UsesWitnessedMixedExternalRegistry(int protocol) noexcept {
    const auto* route = FindMixedNativeRoute(protocol);
    return route && route->witness == MixedNativeWitness::ExternalRegistry;
}

// This policy only restricts an existing native connection. It does not open a
// listener, enable a protocol, or grant authentication or gameplay authority.
// Pending and unknown routes keep their previous behavior through this gate;
// a missing row is not evidence that either transport can serve the protocol.
[[nodiscard]] constexpr bool AllowsMixedNativeLane(
    bool enabled, int protocol, MixedNativeLane lane, bool primary) noexcept {
    if (!enabled) return true;
    const auto* route = FindMixedNativeRoute(protocol);
    return !route || (primary && route->accepts(lane));
}

} // namespace magicstar
