#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace magicstar::translation {

// The legacy skull item carries its species in aux and has no block ID.
// Order is the stock 1.20 aux value. All seven host registries use these
// exact default item states, distinct from the states of placed skulls.
struct Skull120 {
    std::int16_t id;
    std::uint32_t state;
    std::string_view name;
};
inline constexpr Skull120 skulls120[] = {
    {144, 1872108285U, "minecraft:skeleton_skull"},
    {-965, 4196103830U, "minecraft:wither_skeleton_skull"},
    {-966, 235396048U, "minecraft:zombie_head"},
    {-967, 2820137061U, "minecraft:player_head"},
    {-968, 1989274695U, "minecraft:creeper_head"},
    {-969, 3068016895U, "minecraft:dragon_head"},
    {-970, 1460883779U, "minecraft:piglin_head"},
};

// Inventory stacks disambiguate variants with the block state, recipe
// descriptors with the old aux value. A negative aux has no unique inverse.
struct BlockItem120 {
    std::int16_t hostId, clientId, ingredient;
    std::uint16_t first, last;
    std::uint32_t originalBlock, connectedBlock, clientBlock;
    std::string_view name;
    std::string_view clientName, clientStates;

    std::uint32_t hostBlock(int host) const { return host >= 2193 ? connectedBlock : originalBlock; }
    static const BlockItem120* fromHost(int protocol, std::int32_t id);
    static const BlockItem120* fromHost(int protocol, std::string_view name);
    static std::span<const BlockItem120> fromClient(int protocol, std::int32_t id);
};

// The 1.20 wire announces IDs and flags inside #11. #162 then refers to
// those IDs, including definitions with no reversible host item.
struct Items120 {
    struct Entry {
        std::string_view name;
        std::int16_t id;
        bool component;
    };
    std::span<const Entry> entries;
    std::string embedded;
    std::string_view components;

    static const Items120* get(int protocol);
    static constexpr std::string_view clientName(int protocol, std::string_view hostName) {
        // BedrockItemUpgradeSchema 0161 renamed the turtle item before 1.20.60.
        if (protocol <= 630 && hostName == "minecraft:turtle_scute") return "minecraft:scute";
        if (protocol <= 671 && hostName == "minecraft:iron_chain") return "minecraft:chain";
        return hostName;
    }
    std::optional<std::int16_t> find(std::string_view name) const;
};
} // namespace magicstar::translation
