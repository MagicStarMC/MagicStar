#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P630ItemComponentsData.h"
#include "MagicStar/PacketAdapters/P120/P630ItemIdentity.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP630ItemComponentPacketId = 162;

// Bind to the exact 1.20.50.03 table to be sent in #11, not a later 1.20.x
// registry. The caller still owns same-generation publication and routing.
[[nodiscard]] inline bool BuildP630BdsReferenceItemComponents(
    std::string_view embeddedItems, std::string& output) {
    if (embeddedItems.size() != detail::kP630BdsReferenceBodySize) return false;
    static const auto reference = BuildP630BdsReferenceEmbeddedItemRegistry();
    if (embeddedItems != reference) return false;
    std::string body(detail::kP630BdsItemComponentBody);
    output.swap(body);
    return true;
}

} // namespace magicstar::packet_adapters
