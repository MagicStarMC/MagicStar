#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

#include <algorithm>
#include <optional>

namespace magicstar::packet_adapters::detail {

struct P2225EnchantOptionView {
    std::uint8_t cost;
    std::uint8_t highestType;
    std::string_view afterCost;
};

[[nodiscard]] inline std::optional<P2225EnchantOptionView> ReadP2225EnchantOption(P2225InventoryCursor& cursor) {
    const auto cost = cursor.byte();
    const auto start = cursor.offset();
    cursor.take(4); // Little-endian enchantment slot.
    std::uint8_t highestType = 0;
    for (unsigned group = 0; group < 3; ++group) {
        const auto count = cursor.var32();
        if (!cursor.countFits(count, 2)) return std::nullopt;
        for (std::uint32_t index = 0; index < count; ++index) {
            highestType = std::max(highestType, cursor.byte());
            cursor.byte(); // Level.
        }
    }
    cursor.slice(); // Display name.
    cursor.var32(); // BDS recipe network ID, also used by the client's CraftRecipe action.
    if (!cursor.valid()) return std::nullopt;
    return P2225EnchantOptionView{cost, highestType, cursor.since(start)};
}

} // namespace magicstar::packet_adapters::detail
