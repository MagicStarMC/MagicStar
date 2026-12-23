#ifndef MAGICSTAR_PACKET_ADAPTERS_P671_ITEM_IDENTITY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P671_ITEM_IDENTITY_H_

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P120/Data/P671ItemIdentityData.h"

namespace magicstar::packet_adapters {
namespace detail {
[[nodiscard]] constexpr const P671BdsItemFact* FindP671BdsItemFact(
    std::string_view name) noexcept {
    const auto& rows = kP671BdsItemFacts;
    const auto row = std::lower_bound(rows.begin(), rows.end(), name,
        [](const auto& fact, auto key) { return fact.identity.name < key; });
    return row != rows.end() && row->identity.name == name ? &*row : nullptr;
}

[[nodiscard]] constexpr const P671BdsItemFact* FindP671BdsItemFact(
    std::int32_t itemId) noexcept {
    const auto& ids = kP671BdsItemById;
    const auto& rows = kP671BdsItemFacts;
    const auto row = std::lower_bound(ids.begin(), ids.end(), itemId,
        [&rows](auto index, auto key) { return rows[index].identity.item_id < key; });
    return row != ids.end() && rows[*row].identity.item_id == itemId ? &rows[*row] : nullptr;
}
}  // namespace detail

// Exact 671 name/ID only, including registry air identity (-158) but not the
// empty stack sentinel (0). Callers must still validate the native identity,
// metadata, stack state, and the client's active registry. Neither lookup
// guesses a meaning for an unknown ID or a Cloudburst/BDS vs PMMP conflict.
[[nodiscard]] constexpr const P671ItemIdentity* FindP671ItemIdentity(
    std::string_view name) noexcept {
    const auto* fact = detail::FindP671BdsItemFact(name);
    return fact && fact->pmmp_id_agrees ? &fact->identity : nullptr;
}

[[nodiscard]] constexpr const P671ItemIdentity* FindP671ItemIdentity(
    std::int32_t itemId) noexcept {
    const auto* fact = detail::FindP671BdsItemFact(itemId);
    return fact && fact->pmmp_id_agrees ? &fact->identity : nullptr;
}

// Re-encode the BDS-derived snapshot's complete 671 StartGame registry
// for isolated offline probes. This is not an observed byte-for-byte capture,
// does not publish a session registry, and is not an ingress resolver.
[[nodiscard]] inline std::string BuildP671BdsReferenceEmbeddedItemRegistry() {
    const auto& rows = detail::kP671BdsItemFacts;
    std::string body;
    body.reserve(detail::kP671BdsReferenceBodySize);
    wire::appendVarUInt32(body, static_cast<std::uint32_t>(rows.size()));
    for (const auto& fact : rows) {
        wire::appendVarUInt32(body, static_cast<std::uint32_t>(fact.identity.name.size()));
        body.append(fact.identity.name);
        const auto itemId = static_cast<std::uint16_t>(fact.identity.item_id);
        body.push_back(static_cast<char>(itemId));
        body.push_back(static_cast<char>(itemId >> 8));
        body.push_back(static_cast<char>(fact.component_based));
    }
    return body;
}
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P671_ITEM_IDENTITY_H_
