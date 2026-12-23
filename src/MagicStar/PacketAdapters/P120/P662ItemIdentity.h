#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P120/Data/P662ItemIdentityData.h"
#include "MagicStar/PacketAdapters/P120/P671ItemIdentity.h"

namespace magicstar::packet_adapters {
namespace detail {

[[nodiscard]] constexpr const P662BdsItemFact* FindP662BdsItemFact(std::string_view name) noexcept {
    const auto& rows = kP662BdsItemFacts;
    const auto row = std::lower_bound(rows.begin(), rows.end(), name,
        [](const auto& fact, auto key) { return fact.identity.name < key; });
    return row != rows.end() && row->identity.name == name ? &*row : nullptr;
}

[[nodiscard]] constexpr const P662BdsItemFact* FindP662BdsItemFact(std::int32_t itemId) noexcept {
    const auto& ids = kP662BdsItemById;
    const auto row = std::lower_bound(ids.begin(), ids.end(), itemId,
        [](auto index, auto key) { return kP662BdsItemFacts[index].identity.item_id < key; });
    return row != ids.end() && kP662BdsItemFacts[*row].identity.item_id == itemId
        ? &kP662BdsItemFacts[*row] : nullptr;
}

} // namespace detail

// Names/IDs on which all three sources agree. Neither a conflict nor an
// absent name is mapped to another item. Registry air is not the ID-0 stack
// sentinel. Metadata and live session validation are separate.
[[nodiscard]] constexpr const P662ItemIdentity* FindP662ItemIdentity(std::string_view name) noexcept {
    const auto* fact = detail::FindP662BdsItemFact(name);
    return fact && fact->pmmp_id_agrees ? &fact->identity : nullptr;
}

[[nodiscard]] constexpr const P662ItemIdentity* FindP662ItemIdentity(std::int32_t itemId) noexcept {
    const auto* fact = detail::FindP662BdsItemFact(itemId);
    return fact && fact->pmmp_id_agrees ? &fact->identity : nullptr;
}

// Comparison of the independently pinned static identity pairs, not a live
// conversion or a fallback between adjacent numeric IDs.
[[nodiscard]] constexpr const P662ItemIdentity* FindP662ItemIdentityFromP671(std::int32_t itemId) noexcept {
    const auto* source = detail::FindP671BdsItemFact(itemId);
    if (!source || !source->pmmp_id_agrees) return nullptr;
    const auto* target = detail::FindP662BdsItemFact(source->identity.name);
    return target && target->pmmp_id_agrees && target->component_based == source->component_based
        ? &target->identity : nullptr;
}

// The 662 StartGame item-table field, in canonical name order. Its entries
// match the pinned BDS registry but this is not a captured packet or admission.
[[nodiscard]] inline std::string BuildP662BdsReferenceEmbeddedItemRegistry() {
    const auto& rows = detail::kP662BdsItemFacts;
    std::string body;
    body.reserve(detail::kP662BdsReferenceBodySize);
    wire::appendVarUInt32(body, static_cast<std::uint32_t>(rows.size()));
    for (const auto& fact : rows) {
        wire::appendVarUInt32(body, static_cast<std::uint32_t>(fact.identity.name.size()));
        body.append(fact.identity.name);
        const auto id = static_cast<std::uint16_t>(fact.identity.item_id);
        body.push_back(static_cast<char>(id));
        body.push_back(static_cast<char>(id >> 8));
        body.push_back(static_cast<char>(fact.component_based));
    }
    return body;
}

} // namespace magicstar::packet_adapters
