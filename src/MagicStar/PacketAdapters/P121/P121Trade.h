#pragma once

#include "MagicStar/PacketAdapters/P2193/P2193GearContent.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ConvertEarlyP121Trade(int protocol, std::string_view body, std::string& output,
                                               const auto& binding, auto projectBlock,
                                               std::vector<std::uint32_t>* offers = nullptr) {
    std::uint32_t blockVersion;
    switch (protocol) {
    case 685: blockVersion = 18153475U; break;
    case 712: blockVersion = 18158598U; break;
    case 729: blockVersion = 18161159U; break;
    case 748: case 766: blockVersion = 18163713U; break;
    default: return false;
    }
    if (!ValidateLegacyUpdateTrade(body, binding, projectBlock, offers)) return false;
    const auto root = detail::ReadP2225TradeRoot(body);
    const auto recipes = detail::ReadP2225TradeRecipes(*root);
    std::string version;
    wire::appendVarUInt32(version, blockVersion << 1);
    std::string converted(body);
    // The validator requires unchanged block states. Only the palette version differs.
    // Patch equal-width NBT integers in place so prices, IDs and unrelated tags survive.
    if (!detail::VisitNetworkNbtList(*recipes, [&](auto recipe) {
        const auto slots = detail::ReadP2225TradeRecipe(recipe);
        for (auto field : {slots->buy_a, slots->buy_b, slots->sell}) {
            if (!field.type) continue;
            const auto item = detail::ReadP2225TradeItem(field);
            if (!item->block.type) continue;
            if (!detail::VisitNetworkNbtFields(item->block, [&](std::string_view name, auto value) {
                if (name != "version") return true;
                if (value.payload.size() != version.size()) return false;
                converted.replace(value.payload.data() - body.data(), version.size(), version);
                return true;
            })) return false;
        }
        return true;
    })) return false;
    output.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
