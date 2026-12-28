#pragma once

#include "MagicStar/Translation/Inventory.h"
#include "MagicStar/PacketAdapters/P121/P121Trade.h"

namespace magicstar::translation {

inline Delivery offers(Route route, std::string_view body, const ItemTable& items, const BlockMap& blocks,
                       Window& next) {
    using namespace packet_adapters;
    const auto project = [&](std::uint32_t state) { return blocks.toClient(state); };
    // Preserve the server's recipe order, prices and network IDs as one unit.
    // Partial offers could turn an accepted client click into another trade.
    auto ids = std::make_shared<std::vector<std::uint32_t>>();
    std::string encoded;
    const auto early = route.client <= 766 && route.client != 686;
    const auto valid = early
        ? ConvertEarlyP121Trade(route.client, body, encoded, items, project, ids.get())
        : ValidateLegacyUpdateTrade(body, items, project, ids.get());
    if (!valid) return {Action::Unsupported};
    std::ranges::sort(*ids);
    if (std::ranges::adjacent_find(*ids) != ids->end()) return {Action::Malformed};
    next.offers = std::move(ids);
    return early ? Delivery::replace(80, encoded) : Delivery{Action::Pass};
}

} // namespace magicstar::translation
