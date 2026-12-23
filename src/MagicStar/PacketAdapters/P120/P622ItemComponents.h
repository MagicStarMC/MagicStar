#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P622ItemComponentsData.h"
#include "MagicStar/PacketAdapters/P120/P622ItemIdentity.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP622ItemComponentPacketId = 162;

// Only the exact companion 1.20.40.01 #11 registry can bind these roots.
// On failure leave output unchanged; same-session publication is not handled here.
[[nodiscard]] inline bool BuildP622BdsReferenceItemComponents(
    std::string_view embeddedItems, std::string& output) {
    if (embeddedItems.size() != detail::kP622BdsReferenceBodySize) return false;
    static const auto reference = BuildP622BdsReferenceEmbeddedItemRegistry();
    if (embeddedItems != reference) return false;
    std::string body(detail::kP622BdsItemComponentBody);
    output.swap(body);
    return true;
}

} // namespace magicstar::packet_adapters
