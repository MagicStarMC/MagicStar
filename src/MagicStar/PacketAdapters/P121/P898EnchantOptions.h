#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225EnchantOptionReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ConvertP2225EnchantOptionsToP898(int protocol, std::string_view body, std::string& output) {
    if (protocol != 898 || body.size() > kP2225InventoryBodyBudget) return false;
    detail::P2225InventoryCursor cursor(body);
    const auto options = cursor.var32();
    if (options > 3 || !cursor.countFits(options, 10)) return false;
    detail::P2225InventoryWriter writer;
    writer.var32(options);
    for (std::uint32_t i = 0; i < options; ++i) {
        const auto option = detail::ReadP2225EnchantOption(cursor);
        // Both vanilla registries end at Lunge (41). Only the cost changed from VarUInt to byte in 2225.
        if (!option || option->highestType > 41) return false;
        writer.var32(option->cost);
        writer.append(option->afterCost);
    }
    return cursor.finished() && writer.finish(output) == P2225InventoryConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters
