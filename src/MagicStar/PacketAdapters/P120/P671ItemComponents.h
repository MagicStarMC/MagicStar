#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P671ItemComponentsData.h"
#include "MagicStar/PacketAdapters/P120/P671ItemIdentity.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP671ItemComponentPacketId = 0xa2;

// ItemComponent depends on the exact identity and flags published in
// StartGame for the same vanilla session. Never combine the BDS-derived
// reference packet with a custom, partial, or other protocol registry.
// This returns only the packet body and does not select a route or session.
[[nodiscard]] inline bool BuildP671BdsReferenceItemComponents(
    std::string_view embeddedItems, std::string& output) {
    if (embeddedItems.size() != detail::kP671BdsReferenceBodySize) return false;
    static const auto reference = BuildP671BdsReferenceEmbeddedItemRegistry();
    if (embeddedItems != reference) return false;

    std::string body(detail::kP671BdsItemComponentBody);
    output.swap(body);
    return true;
}

}  // namespace magicstar::packet_adapters
