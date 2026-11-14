#pragma once

#include "MagicStar/PacketAdapters/P2225BlockProjectionData.h"

#include <algorithm>
#include <limits>
#include <optional>

namespace magicstar::packet_adapters {

// Candidate registry lookup only; a known source can still have no target representation.
[[nodiscard]] inline std::optional<std::uint32_t> projectP2225BlockNetworkIdToP1001(std::uint32_t source) {
    auto const& rows = detail::kP2225BlockProjectionRows;
    auto found = std::lower_bound(rows.begin(), rows.end(), source, [](auto const& row, std::uint32_t id) {
        return row.source < id;
    });
    if (found == rows.end() || found->source != source
        || found->target > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(found->target);
}

} // namespace magicstar::packet_adapters
