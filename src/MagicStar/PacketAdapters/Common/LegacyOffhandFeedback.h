#pragma once

#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"

namespace magicstar::packet_adapters {

// Server feedback only. Older clients have no hand field. An unsolicited
// ClickAir with no inventory actions carries no change or request to settle.
[[nodiscard]] inline bool OmitLegacyOffhandShieldFeedback(
    int protocol, std::uint64_t recipient, std::string_view body, auto resolveItem) {
    if (!recipient || (protocol != 2168 && protocol != 1001 && protocol != 975 &&
                       protocol != 944 && protocol != 924 && !P121ReadinessBit(protocol)))
        return false;
    // Request 0, no legacy slots, UseItem, zero actions. Keep the fast path
    // for every state-bearing packet independent of item registry lookups.
    constexpr std::string_view header{"\0\0\2\0", 4};
    if (body.size() > kP2225InventoryBodyBudget || !body.starts_with(header)) return false;
    detail::P2225InventoryCursor cursor(body.substr(header.size()));
    detail::P2225TransactionUseView use;
    if (!detail::ReadP2225TransactionUse(cursor, 2, use) || !cursor.finished() ||
        use.hand != 1 || use.action != 1 || use.trigger > 2 || use.face != 255 ||
        use.block != 0 || use.slot < 0 || use.slot > 8)
        return false;
    const auto& item = use.item;
    // The minimum shield extra includes the NBT length, two lists and blocking tick.
    if (!item.item_id || item.count != 1 || item.block_network_id || item.user_data.size() < 18 ||
        (item.has_stack_network_id && !item.stack_network_id)) return false;
    const auto identity = resolveItem(item.item_id, item.metadata);
    return identity && identity->identifier == "minecraft:shield" && !identity->blockNetworkId;
}

} // namespace magicstar::packet_adapters
