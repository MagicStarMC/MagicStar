#pragma once

#include "MagicStar/Translation/Inventory.h"
#include "MagicStar/Registries/Items120.h"
#include "MagicStar/PacketAdapters/P121/P121Trade.h"

namespace magicstar::translation {

inline packet_adapters::TradeItemTarget tradeItem120(const packet_adapters::detail::P2225TradeItem& item,
                                                    const ItemTable& items, const BlockMap& blocks) {
    using namespace packet_adapters::detail;
    const int protocol = items.protocol();
    if (item.block.type) {
        // A flattened name can share its legacy ID with several different
        // stacks. Require the same host state that inventory can round-trip.
        if (const auto* row = BlockItem120::fromHost(protocol, item.name)) {
            if (!items.KnowsHostId(row->hostId) || items.announcedId(row->clientName) != row->clientId ||
                (item.metadata != 0 && item.metadata != 32767)) return {};
            const auto block = ReadP2225TradeBlock(item.block);
            if (!block || block->name != item.name || block->version != kP2225TradeBlockVersion) return {};
            const auto hashes = HashP2225TradeBlock(*block);
            if (!hashes || hashes->network_id != row->hostBlock(items.hostProtocol())) return {};
            return {row->clientName, row->clientStates};
        }
    }
    if (!ValidateLegacyTradeItem(item, items, [&](auto state) { return blocks.toClient(state); })) return {};
    return {Items120::clientName(protocol, item.name)};
}

// Keep the server's slot indices even when a wandering trader sells a block
// absent from the client palette. A sold-out barrier is display-only. Never
// substitute prices, input items or the product of an executable recipe.
inline bool unavailableTraderSlots(std::string_view body, int protocol, std::string& display,
                                   std::vector<std::uint32_t>& blocked) {
    using namespace packet_adapters::detail;
    if (body.size() > kP2225UpdateTradeBudget || body.size() < 2 || body[1] != kP2225TradeWindowType) return false;
    PacketCursor header(body);
    header.skip(2);
    header.vars(2);
    header.var64();
    header.var64();
    if (header.readString() != "entity.wandering_trader.name") return false;
    const auto root = ReadP2225TradeRoot(body);
    if (!root) return false;
    const auto recipes = ReadP2225TradeRecipes(*root);
    if (!recipes) return false;
    StartGameWriter barrier;
    barrier.byte(8); barrier.string("Name"); barrier.string("minecraft:barrier");
    barrier.byte(1); barrier.string("Count"); barrier.byte(1);
    barrier.byte(2); barrier.string("Damage"); barrier.little16(0);
    barrier.byte(0);
    std::vector<std::uint32_t> ids;
    std::size_t start{};
    auto replace = [&](std::string_view field, std::string_view value) {
        const auto offset = static_cast<std::size_t>(field.data() - body.data());
        display.append(body.substr(start, offset - start));
        display.append(value);
        start = offset + field.size();
    };
    if (!VisitNetworkNbtList(*recipes, [&](auto recipe) {
        const auto slots = ReadP2225TradeRecipe(recipe, &ids);
        if (!slots) return false;
        const auto item = ReadP2225TradeItem(slots->sell);
        if (!item) return false;
        if (item->name != "minecraft:pale_moss_block" &&
            !(protocol <= 594 && item->name == "minecraft:small_dripleaf_block")) return true;
        if (item->metadata || !item->block.type ||
            !ValidateLegacyTradeBlock(item->block, item->name, [](auto state) { return state; })) return false;
        std::array<NetworkNbtValueView, 2> limits{};
        if (!ReadP2225TradeFields(recipe, {{"uses", 3}, {"maxUses", 3}}, limits)) return false;
        const auto& [used, maximum] = limits;
        if (!used.type || !maximum.type || PacketCursor(used.payload).signed32() < 0 ||
            PacketCursor(maximum.payload).signed32() <= 0) return false;
        blocked.push_back(ids.back());
        const auto sell = slots->sell.payload;
        if (used.payload.data() < sell.data()) replace(used.payload, maximum.payload);
        replace(sell, barrier.bytes);
        if (used.payload.data() > sell.data()) replace(used.payload, maximum.payload);
        return true;
    }) || blocked.empty() || blocked.size() == ids.size()) return false;
    display.append(body.substr(start));
    return true;
}

inline Delivery offers(Route route, std::string_view body, const ItemTable& items, const BlockMap& blocks,
                       Window& next) {
    using namespace packet_adapters;
    const auto project = [&](std::uint32_t state) { return blocks.toClient(state); };
    // Preserve the server's recipe order, prices and network IDs as one unit.
    // Partial offers could turn an accepted client click into another trade.
    auto ids = std::make_shared<std::vector<std::uint32_t>>();
    std::string encoded;
    const auto early = route.client <= 766 && route.client != 686;
    bool valid;
    std::vector<std::uint32_t> blocked;
    if (route.client <= 671) {
        const auto projectItem = [&](const auto& item) { return tradeItem120(item, items, blocks); };
        valid = ConvertEarlyTrade(route.client, body, encoded, ids.get(), projectItem);
        if (!valid) {
            std::string display;
            valid = unavailableTraderSlots(body, route.client, display, blocked) &&
                    ConvertEarlyTrade(route.client, display, encoded, ids.get(), projectItem);
        }
    } else if (early) valid = ConvertEarlyP121Trade(route.client, body, encoded, items, project, ids.get());
    else valid = ValidateLegacyUpdateTrade(body, items, project, ids.get());
    if (!valid) return {Action::Unsupported};
    std::ranges::sort(*ids);
    if (std::ranges::adjacent_find(*ids) != ids->end()) return {Action::Malformed};
    if (!blocked.empty()) {
        std::ranges::sort(blocked);
        std::erase_if(*ids, [&](auto id) { return std::ranges::binary_search(blocked, id); });
    }
    next.offers = std::move(ids);
    return early ? Delivery::replace(80, encoded) : Delivery{Action::Pass};
}

} // namespace magicstar::translation
