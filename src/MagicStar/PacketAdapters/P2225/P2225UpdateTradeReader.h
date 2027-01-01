#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/Common/BlockStateNetworkHash.h"
#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"

namespace magicstar::packet_adapters::detail {

// Inspection allowance for the source body, independent of the wire format.
inline constexpr std::size_t kP2225UpdateTradeBudget = 8U * 1024U * 1024U;
inline constexpr char kP2225TradeWindowType = 15;
inline constexpr std::int32_t kP2225TradeBlockVersion = 18168865;

[[nodiscard]] inline std::optional<NetworkNbtValueView> ReadP2225TradeRoot(
    std::string_view body) {
    PacketCursor cursor(body);
    cursor.skip(2); // Window ID and type. Each target decides when to check the type.
    cursor.vars(2); // Size and tier.
    cursor.var64(); // Merchant unique ID.
    cursor.var64(); // Last trading player unique ID.
    cursor.string();
    cursor.booleans(2);
    NetworkNbtValueView root;
    if (!ReadNetworkNbtCompoundView(cursor, body, root) || !cursor.finished()) return std::nullopt;
    return root;
}

struct P2225TradeNbtField {
    std::string_view name;
    std::uint8_t type;
};

template <std::size_t N>
[[nodiscard]] bool ReadP2225TradeFields(
    NetworkNbtValueView compound,
    const P2225TradeNbtField (&expected)[N],
    std::array<NetworkNbtValueView, N>& fields
) {
    return VisitNetworkNbtFields(compound, [&](std::string_view name, NetworkNbtValueView value) {
        for (std::size_t index = 0; index < N; ++index) {
            if (name != expected[index].name) continue;
            if (value.type != expected[index].type || fields[index].type != 0) return false;
            fields[index] = value;
            break;
        }
        return true;
    });
}

[[nodiscard]] inline std::optional<NetworkNbtValueView> ReadP2225TradeRecipes(NetworkNbtValueView root) {
    std::array<NetworkNbtValueView, 1> fields{};
    if (!ReadP2225TradeFields(root, {{"Recipes", 9}}, fields) || fields.front().type == 0) return std::nullopt;
    const auto recipes = fields.front();
    const auto element_type = recipes.payload.front();
    if (element_type != 0 && element_type != 10) return std::nullopt;
    return recipes;
}

struct P2225TradeRecipeSlots {
    NetworkNbtValueView buy_a;
    NetworkNbtValueView buy_b;
    NetworkNbtValueView sell;
};

[[nodiscard]] inline std::optional<P2225TradeRecipeSlots> ReadP2225TradeRecipe(
    NetworkNbtValueView recipe, std::vector<std::uint32_t>* offers = nullptr) {
    std::array<NetworkNbtValueView, 4> fields{};
    if (!ReadP2225TradeFields(recipe, {{"buyA", 10}, {"buyB", 10}, {"sell", 10}, {"netId", 3}}, fields))
        return std::nullopt;
    const auto& [buy_a, buy_b, sell, net_id] = fields;
    if (buy_a.type == 0 || sell.type == 0) return std::nullopt;
    if (offers) {
        if (!net_id.type || offers->size() >= 1024) return std::nullopt;
        const auto id = PacketCursor(net_id.payload).signed32();
        if (id <= 0) return std::nullopt;
        offers->push_back(static_cast<std::uint32_t>(id));
    }
    return P2225TradeRecipeSlots{buy_a, buy_b, sell};
}

struct P2225TradeItem {
    std::string_view name;
    std::uint16_t metadata;
    NetworkNbtValueView block;
    std::string_view name_payload; // Includes the network string length for a variable-width rename.
};

[[nodiscard]] inline std::optional<P2225TradeItem> ReadP2225TradeItem(NetworkNbtValueView item) {
    std::array<NetworkNbtValueView, 4> fields{};
    if (!ReadP2225TradeFields(item, {{"Name", 8}, {"Count", 1}, {"Damage", 2}, {"Block", 10}}, fields))
        return std::nullopt;
    const auto& [name, count, damage, block] = fields;
    if (name.type == 0 || count.type == 0 || damage.type == 0) return std::nullopt;
    return P2225TradeItem{PacketCursor(name.payload).readString(), PacketCursor(damage.payload).little16(),
                          block, name.payload};
}

struct P2225TradeBlock {
    std::string_view name;
    std::int32_t version;
    NetworkNbtValueView states;
};

[[nodiscard]] inline std::optional<P2225TradeBlock> ReadP2225TradeBlock(NetworkNbtValueView block) {
    std::array<NetworkNbtValueView, 3> fields{};
    if (!ReadP2225TradeFields(block, {{"name", 8}, {"states", 10}, {"version", 3}}, fields)) return std::nullopt;
    const auto& [name, states, version] = fields;
    if (name.type == 0 || states.type == 0 || version.type == 0) return std::nullopt;
    return P2225TradeBlock{PacketCursor(name.payload).readString(), PacketCursor(version.payload).signed32(), states};
}

struct P2225TradeBlockHashes {
    std::uint32_t nbt_hash;
    std::uint32_t network_id;
};

// Keep hashing separate from field reading so the target checks version and
// name before inspecting the supported property kinds and hash domain.
[[nodiscard]] inline std::optional<P2225TradeBlockHashes> HashP2225TradeBlock(const P2225TradeBlock& block) {
    std::vector<BlockStateHashProperty> properties;
    if (!VisitNetworkNbtFields(block.states, [&](std::string_view key, NetworkNbtValueView value) {
            if (properties.size() == kBlockStatePropertyBudget) return false;
            PacketCursor property(value.payload);
            switch (value.type) {
            case 1: properties.push_back({key, property.byte()}); break;
            case 3: properties.push_back({key, property.signed32()}); break;
            case 8: properties.push_back({key, property.readString()}); break;
            default: return false;
            }
            return true;
        })) return std::nullopt;

    const auto raw_hash = blockStateNbtHash(block.name, properties);
    const auto network_id = blockStateNetworkHash(block.name, properties);
    if (!raw_hash || !network_id) return std::nullopt;
    return P2225TradeBlockHashes{*raw_hash, *network_id};
}

} // namespace magicstar::packet_adapters::detail
