#pragma once

#include "mc/network/packet/LocatorBarPacket.h"

#include <algorithm>
#include <cstddef>

namespace magicstar::native {

inline bool ValidateLegacyLocatorBar(const LocatorBarPacket& packet) {
    constexpr std::size_t kMaxWaypoints = 40000;
    const auto& waypoints = *packet.mWaypoints;
    return waypoints.size() <= kMaxWaypoints && std::ranges::all_of(waypoints, [](const auto& waypoint) {
        return waypoint.mAction <= ServerWaypointGroup::Action::Update;
    });
}

} // namespace magicstar::native
