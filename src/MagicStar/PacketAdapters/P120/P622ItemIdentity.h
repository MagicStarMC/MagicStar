#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P120/Data/P622ItemIdentityData.h"

namespace magicstar::packet_adapters {

// Exact 1.20.40.01 vanilla identity, not an alias or live stack binding.
// This registry's air ID (-158) is not the empty-stack sentinel (0).
[[nodiscard]] constexpr const P622ItemIdentity* FindP622ItemIdentity(std::string_view name) noexcept {
    const auto& entries = detail::kP622BdsItemFacts;
    const auto row = std::lower_bound(entries.begin(), entries.end(), name,
        [](const auto& fact, auto key) { return fact.name < key; });
    return row != entries.end() && row->name == name ? &*row : nullptr;
}

[[nodiscard]] constexpr const P622ItemIdentity* FindP622ItemIdentity(std::int32_t itemId) noexcept {
    const auto& ids = detail::kP622BdsItemById;
    const auto& entries = detail::kP622BdsItemFacts;
    const auto row = std::lower_bound(ids.begin(), ids.end(), itemId,
        [](auto index, auto key) { return detail::kP622BdsItemFacts[index].item_id < key; });
    return row != ids.end() && entries[*row].item_id == itemId ? &entries[*row] : nullptr;
}

// Canonical name-ordered #11 item-table field, not a full StartGame body.
[[nodiscard]] inline std::string BuildP622BdsReferenceEmbeddedItemRegistry() {
    const auto& entries = detail::kP622BdsItemFacts;
    std::string body;
    body.reserve(detail::kP622BdsReferenceBodySize);
    wire::appendVarUInt32(body, static_cast<std::uint32_t>(entries.size()));
    for (const auto& entry : entries) {
        wire::appendVarUInt32(body, static_cast<std::uint32_t>(entry.name.size()));
        body.append(entry.name);
        const auto id = static_cast<std::uint16_t>(entry.item_id);
        body.push_back(static_cast<char>(id));
        body.push_back(static_cast<char>(id >> 8));
        body.push_back(static_cast<char>(entry.component_based));
    }
    return body;
}

} // namespace magicstar::packet_adapters
