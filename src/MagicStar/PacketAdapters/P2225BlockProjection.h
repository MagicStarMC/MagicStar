#pragma once

#include "MagicStar/PacketAdapters/P2225BlockProjectionData.h"

#include <algorithm>
#include <limits>
#include <optional>

namespace magicstar::packet_adapters {

namespace detail {
[[nodiscard]] inline P2225BlockProjectionRow const* findP2225BlockProjectionRow(std::uint32_t source) {
    auto const& rows = kP2225BlockProjectionRows;
    auto found = std::lower_bound(rows.begin(), rows.end(), source, [](auto const& row, std::uint32_t id) {
        return row.source < id;
    });
    return found != rows.end() && found->source == source ? &*found : nullptr;
}
} // namespace detail

[[nodiscard]] inline bool matchesP2225BlockProjectionSource(std::uint32_t source, std::uint32_t rawHash) {
    auto row = detail::findP2225BlockProjectionRow(source);
    return row && row->sourceHash == rawHash;
}

// Candidate registry lookup only; a known source can still have no target representation.
[[nodiscard]] inline std::optional<std::uint32_t> projectP2225BlockNetworkIdToP1001(std::uint32_t source) {
    auto row = detail::findP2225BlockProjectionRow(source);
    if (!row || row->target > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(row->target);
}

// Only world rendering uses aliases: they do not make the original item representable.
[[nodiscard]] inline std::optional<std::uint32_t> projectP2225TerrainBlockToP1001(std::uint32_t source) {
    if (auto target = projectP2225BlockNetworkIdToP1001(source)) { return target; }
    auto const& aliases = detail::kP2225TerrainAliasRows;
    auto found = std::lower_bound(aliases.begin(), aliases.end(), source, [](auto const& row, std::uint32_t id) {
        return row.source < id;
    });
    if (found == aliases.end() || found->source != source) { return std::nullopt; }
    return found->target;
}

} // namespace magicstar::packet_adapters
