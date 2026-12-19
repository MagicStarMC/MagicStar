#pragma once

#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P2225/P2225EnchantOptionReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"

#include <utility>

namespace magicstar::packet_adapters {

namespace detail {
[[nodiscard]] inline bool WriteLegacyEnchantOptions(std::string_view body, std::string& output,
                                                   std::uint8_t highestSupportedType) {
    if (body.size() > kP2225InventoryBodyBudget) return false;
    detail::P2225InventoryCursor cursor(body);
    const auto options = cursor.var32();
    if (options > 3 || !cursor.countFits(options, 10)) return false;
    detail::P2225InventoryWriter writer;
    writer.var32(options);
    for (std::uint32_t i = 0; i < options; ++i) {
        const auto option = detail::ReadP2225EnchantOption(cursor);
        if (!option || option->highestType > highestSupportedType) return false;
        writer.var32(option->cost);
        writer.append(option->afterCost);
    }
    return cursor.finished() && writer.finish(output) == P2225InventoryConversionStatus::Converted;
}
} // namespace detail

[[nodiscard]] inline bool ConvertP2225EnchantOptionsToP898(int protocol, std::string_view body, std::string& output) {
    return protocol == 898 && detail::WriteLegacyEnchantOptions(body, output, 41);
}

[[nodiscard]] bool DispatchLegacyEnchantOptions(int protocol, std::string_view body, auto&& send) {
    // Through 944 the cost is VarUInt. The stable pre-898 registry ends at
    // Breach (40). Preserve each complete group and its server recipe ID.
    std::string target;
    if (protocol == 898) {
        if (!ConvertP2225EnchantOptionsToP898(protocol, body, target)) return false;
    } else if (protocol == 924 || protocol == 944) {
        if (!detail::WriteLegacyEnchantOptions(body, target, 41)) return false;
    } else if (protocol < 898 && P121ReadinessBit(protocol)) {
        if (!detail::WriteLegacyEnchantOptions(body, target, 40)) return false;
    } else {
        return false;
    }
    return send(std::move(target));
}

} // namespace magicstar::packet_adapters
