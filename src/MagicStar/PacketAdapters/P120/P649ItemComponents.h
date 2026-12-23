#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P649ItemComponentsData.h"
#include "MagicStar/PacketAdapters/P120/P649ItemIdentity.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP649ItemComponentPacketId = 0xa2;

// The exact 649 StartGame item field for this generation is required. The
// caller handles delivery order and admission. No later registry is accepted.
[[nodiscard]] inline bool BuildP649BdsReferenceItemComponents(
    std::string_view embeddedItems, std::string& output) {
    if (embeddedItems.size() != detail::kP649BdsReferenceBodySize) return false;
    static const auto reference = BuildP649BdsReferenceEmbeddedItemRegistry();
    if (embeddedItems != reference) return false;
    std::string body(detail::kP649BdsItemComponentBody);
    output.swap(body);
    return true;
}

} // namespace magicstar::packet_adapters
