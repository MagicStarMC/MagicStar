#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P120/Data/P649ItemIdentityData.h"

namespace magicstar::packet_adapters {

// Static names and signed IDs agreed by all three pinned sources. Registry
// air is -158, not the ID-0 stack sentinel. This does not map stack metadata.
[[nodiscard]] constexpr const P649ItemIdentity* FindP649ItemIdentity(std::string_view name) noexcept {
    const auto& rows = detail::kP649BdsItemFacts;
    const auto row = std::lower_bound(rows.begin(), rows.end(), name,
        [](const auto& fact, auto key) { return fact.identity.name < key; });
    return row != rows.end() && row->identity.name == name && row->agreed ? &row->identity : nullptr;
}

[[nodiscard]] constexpr const P649ItemIdentity* FindP649ItemIdentity(std::int32_t itemId) noexcept {
    const auto& ids = detail::kP649BdsItemById;
    const auto& rows = detail::kP649BdsItemFacts;
    const auto index = std::lower_bound(ids.begin(), ids.end(), itemId,
        [&rows](auto row, auto key) { return rows[row].identity.item_id < key; });
    if (index == ids.end()) return nullptr;
    const auto& row = rows[*index];
    return row.identity.item_id == itemId && row.agreed ? &row.identity : nullptr;
}

// Canonical item field for StartGame, not a full packet or captured join.
// The complete reference uses the verified BDS rows, including the names
// where another server implementation has different runtime assignments.
[[nodiscard]] inline std::string BuildP649BdsReferenceEmbeddedItemRegistry() {
    const auto& rows = detail::kP649BdsItemFacts;
    std::string body;
    body.reserve(detail::kP649BdsReferenceBodySize);
    wire::appendVarUInt32(body, static_cast<std::uint32_t>(rows.size()));
    for (const auto& row : rows) {
        wire::appendVarUInt32(body, static_cast<std::uint32_t>(row.identity.name.size()));
        body.append(row.identity.name);
        const auto bits = static_cast<std::uint16_t>(row.identity.item_id);
        body.push_back(static_cast<char>(bits));
        body.push_back(static_cast<char>(bits >> 8));
        body.push_back(static_cast<char>(row.component_based));
    }
    return body;
}

} // namespace magicstar::packet_adapters
