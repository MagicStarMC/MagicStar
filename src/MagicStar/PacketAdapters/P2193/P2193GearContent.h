#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"
#include "MagicStar/PacketAdapters/P2168/P2168OptionalBootstrap.h"
#include "MagicStar/PacketAdapters/P2193/P2193BlockProjection.h"
#include "MagicStar/PacketAdapters/P2193/P2193ItemRegistry.h"
#include "MagicStar/PacketAdapters/P2225/P2225UpdateEquipReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225UpdateTradeReader.h"

namespace magicstar::packet_adapters {
namespace detail {

[[nodiscard]] inline bool ValidateLegacyTradeBlock(NetworkNbtValueView block_field, std::string_view item_name,
                                                    auto projectBlock) {
    const auto block = ReadP2225TradeBlock(block_field);
    if (!block || block->version != kP2225TradeBlockVersion) return false;
    const auto block_name = block->name;
    constexpr std::string_view item_prefix = "minecraft:item.";
    constexpr std::string_view block_prefix = "minecraft:";
    if (item_name != block_name &&
        !(item_name.starts_with(item_prefix) && block_name.starts_with(block_prefix) &&
          item_name.substr(item_prefix.size()) == block_name.substr(block_prefix.size()))) return false;

    const auto hashes = HashP2225TradeBlock(*block);
    // A different hash means the target has a different state compound. The
    // ID projection alone cannot justify retaining that compound in item NBT.
    return hashes && matchesP2225BlockProjectionSource(hashes->network_id, hashes->nbt_hash) &&
           projectBlock(hashes->network_id) == hashes->network_id;
}

[[nodiscard]] inline bool ValidateLegacyTradeItem(const P2225TradeItem& item, const auto& binding, auto projectBlock) {
    if (!binding.ContainsName(item.name)) return false;
    const auto item_name = item.name;
    const auto metadata = item.metadata;
    // Two new potion effects also occupy the next two tipped-arrow values.
    if ((item_name == "minecraft:arrow" && (metadata == 48 || metadata == 49)) ||
        ((item_name == "minecraft:potion" || item_name == "minecraft:splash_potion" ||
          item_name == "minecraft:lingering_potion") && (metadata == 47 || metadata == 48))) return false;
    return item.block.type == 0 || ValidateLegacyTradeBlock(item.block, item_name, projectBlock);
}

[[nodiscard]] inline bool VisitLegacyTradeItems(std::string_view body, std::vector<std::uint32_t>* offers,
                                               auto visit) {
    if (body.size() > kP2225UpdateTradeBudget || body.size() < 2 || body[1] != kP2225TradeWindowType)
        return false;
    const auto root = ReadP2225TradeRoot(body);
    if (!root) return false;
    const auto recipes = ReadP2225TradeRecipes(*root);
    if (!recipes) return false;
    return VisitNetworkNbtList(*recipes, [&](auto recipe) {
        const auto slots = ReadP2225TradeRecipe(recipe, offers);
        if (!slots) return false;
        for (auto field : {slots->buy_a, slots->buy_b, slots->sell}) {
            if (!field.type) continue;
            const auto item = ReadP2225TradeItem(field);
            if (!item || !visit(*item)) return false;
        }
        return true;
    });
}

template <typename Binding>
[[nodiscard]] inline bool ValidateLegacyEquipItem(std::string_view name, const Binding& binding) {
    constexpr std::pair<std::string_view, std::string_view> aliases[] = {
        {"minecraft:horsearmoriron", "minecraft:iron_horse_armor"},
        {"minecraft:horsearmorleather", "minecraft:leather_horse_armor"},
        {"minecraft:horsearmorgold", "minecraft:golden_horse_armor"},
        {"minecraft:horsearmordiamond", "minecraft:diamond_horse_armor"},
    };
    for (const auto& [alias, advertised] : aliases) {
        if (name == alias) return binding.ContainsName(advertised);
    }
    if (name == "minecraft:carpet") {
        constexpr std::string_view carpet_items[] = {
            "minecraft:white_carpet", "minecraft:orange_carpet", "minecraft:magenta_carpet", "minecraft:light_blue_carpet",
            "minecraft:yellow_carpet", "minecraft:lime_carpet", "minecraft:pink_carpet", "minecraft:gray_carpet",
            "minecraft:light_gray_carpet", "minecraft:cyan_carpet", "minecraft:purple_carpet", "minecraft:blue_carpet",
            "minecraft:brown_carpet", "minecraft:green_carpet", "minecraft:red_carpet", "minecraft:black_carpet",
        };
        return std::ranges::all_of(carpet_items, [&](std::string_view item_name) { return binding.ContainsName(item_name); });
    }
    return binding.ContainsName(name);
}

} // namespace detail

[[nodiscard]] inline bool ValidateLegacyUpdateTrade(std::string_view body, const auto& binding, auto projectBlock,
                                                    std::vector<std::uint32_t>* offers = nullptr) {
    // Keep every offer, stack tag, network ID and price byte-exact. Removing an
    // offer would change the authoritative server recipe table seen by the UI.
    return detail::VisitLegacyTradeItems(body, offers, [&](const auto& item) {
        return detail::ValidateLegacyTradeItem(item, binding, projectBlock);
    });
}

[[nodiscard]] inline bool ValidateP2193UpdateTrade(std::string_view body, const P2193ItemBinding& binding) {
    return ValidateLegacyUpdateTrade(body, binding, ProjectP2225BlockNetworkIdToP2193);
}

template <typename Binding>
[[nodiscard]] inline bool SupportsLegacyMountItems(detail::P2225MountEquipLayout layout, const Binding& binding,
        std::span<const std::string_view> horseArmor = detail::kP2225HorseArmor) {
    using Layout = detail::P2225MountEquipLayout;
    const auto has_item = [&binding](std::string_view name) {
        return detail::ValidateLegacyEquipItem(name, binding);
    };
    switch (layout) {
    case Layout::Invalid:
        return false;
    case Layout::Saddle:
        return has_item(detail::kP2225Saddle[0]);
    case Layout::Carpet:
        return has_item(detail::kP2225Carpet[0]);
    case Layout::HorseArmor:
        return has_item(detail::kP2225Saddle[0]) && std::ranges::all_of(horseArmor, has_item);
    case Layout::NautilusArmor:
        // Only the accepted armor denotes items. The default is a slot marker.
        return has_item(detail::kP2225Saddle[0]) && std::ranges::all_of(detail::kP2225NautilusArmor, has_item);
    }
    return false;
}

[[nodiscard]] inline bool ValidateLegacyUpdateEquip(std::string_view body, const auto& binding,
        std::span<const std::string_view> horseArmor = detail::kP2225HorseArmor) {
    return SupportsLegacyMountItems(detail::ReadP2225MountEquipLayout(body, horseArmor), binding, horseArmor);
}

[[nodiscard]] inline bool ValidateP2193UpdateEquip(std::string_view body, const P2193ItemBinding& binding) {
    return ValidateLegacyUpdateEquip(body, binding);
}

[[nodiscard]] inline bool ValidateP2193TrimData(std::string_view body, const P2193ItemBinding& binding) {
    if (body.size() > 8U * 1024U * 1024U) return false;
    detail::PacketCursor cursor(body);
    const auto patterns = cursor.count(cursor.var32(), 2);
    for (std::uint32_t index = 0; index < patterns; ++index) {
        const auto item = cursor.readString();
        const auto pattern = cursor.readString();
        if (pattern.empty() || !binding.ContainsName(item)) return false;
    }
    const auto materials = cursor.count(cursor.var32(), 3);
    for (std::uint32_t index = 0; index < materials; ++index) {
        const auto material = cursor.readString();
        cursor.string(); // Presentation color
        const auto item = cursor.readString();
        if (material.empty() || !binding.ContainsName(item)) return false;
    }
    return cursor.finished();
}

[[nodiscard]] inline bool ValidateP2193OpenSign(std::string_view body) {
    detail::PacketCursor cursor(body);
    cursor.vars(3); // Block position (three Zigzag VarInt32s)
    (void)cursor.boolean();
    return cursor.finished();
}

[[nodiscard]] inline bool ValidateP2193FurnaceOptions(std::string_view body) {
    return detail::InspectFurnaceOptionsBody(body) == P2168OptionalBootstrapStatus::kValidated;
}

} // namespace magicstar::packet_adapters
