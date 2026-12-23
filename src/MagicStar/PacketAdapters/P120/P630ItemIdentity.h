#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P120/Data/P630ItemIdentityData.h"

namespace magicstar::packet_adapters {

// Exact 1.20.50.03 identity, not an alias, metadata conversion or live stack
// binding. Registry air (-158) is not the empty-stack sentinel (0).
[[nodiscard]] constexpr const P630ItemIdentity* FindP630ItemIdentity(std::string_view name) noexcept {
    const auto& entries = detail::kP630BdsItemFacts;
    const auto row = std::lower_bound(entries.begin(), entries.end(), name,
        [](const auto& fact, auto key) { return fact.name < key; });
    return row != entries.end() && row->name == name ? &*row : nullptr;
}

[[nodiscard]] constexpr const P630ItemIdentity* FindP630ItemIdentity(std::int32_t itemId) noexcept {
    const auto& ids = detail::kP630BdsItemById;
    const auto& entries = detail::kP630BdsItemFacts;
    const auto row = std::lower_bound(ids.begin(), ids.end(), itemId,
        [&entries](auto index, auto key) { return entries[index].item_id < key; });
    return row != ids.end() && entries[*row].item_id == itemId ? &entries[*row] : nullptr;
}

// Rebuild the verified item field of #11 in canonical name order. This
// does not build a full StartGame, emit #162 component NBT, or enable a route.
[[nodiscard]] inline std::string BuildP630BdsReferenceEmbeddedItemRegistry() {
    const auto& entries = detail::kP630BdsItemFacts;
    std::string body;
    body.reserve(detail::kP630BdsReferenceBodySize);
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
