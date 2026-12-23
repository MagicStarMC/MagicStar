#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P662ItemComponentsData.h"
#include "MagicStar/PacketAdapters/P120/P662ItemIdentity.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP662ItemComponentPacketId = 0xa2;

// The companion StartGame registry (same authenticated connection generation)
// must have the exact shipped 662 names, IDs and component flags. This only
// builds the legacy packet body; it does not authorize or select a route.
[[nodiscard]] inline bool BuildP662BdsReferenceItemComponents(
    std::string_view embeddedItems, std::string& output) {
    if (embeddedItems.size() != detail::kP662BdsReferenceBodySize) return false;
    static const auto reference = BuildP662BdsReferenceEmbeddedItemRegistry();
    if (embeddedItems != reference) return false;
    std::string body(detail::kP662BdsItemComponentBody);
    output.swap(body);
    return true;
}

} // namespace magicstar::packet_adapters
