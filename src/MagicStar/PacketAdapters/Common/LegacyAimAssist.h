#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

struct LegacyAimCatalog {
    std::set<std::string, std::less<>> categories;
    std::set<std::string, std::less<>> presets;
};

struct LegacyAimUpdate {
    LegacyAimCatalog catalog;
    std::string body;
};

namespace detail {

inline bool HasLegacyAimAssist(int protocol) {
    return protocol == 924 || protocol == 944 || protocol == 975 ||
           (protocol >= 729 && P121ReadinessBit(protocol));
}

// These names are shared by the vanilla aim definitions. Their identifiers
// do not always match the block palette (notably oak_button).
inline bool KnownAimBlock(std::string_view name) {
    static constexpr std::array<std::string_view, 17> names{
        "minecraft:acacia_log", "minecraft:bedrock", "minecraft:birch_button",
        "minecraft:birch_log", "minecraft:cauldron", "minecraft:cherry_log",
        "minecraft:dark_oak_button", "minecraft:dark_oak_log", "minecraft:jungle_log",
        "minecraft:lava", "minecraft:lever", "minecraft:mangrove_log", "minecraft:oak_button",
        "minecraft:oak_log", "minecraft:spruce_button", "minecraft:spruce_log", "minecraft:water"};
    return std::ranges::binary_search(names, name);
}

} // namespace detail

[[nodiscard]] inline std::optional<std::string> ProjectLegacyAimAssist(
    int protocol, std::string_view body, const LegacyAimCatalog* published) {
    if (!detail::HasLegacyAimAssist(protocol) || body.size() > 65536) return std::nullopt;
    detail::PacketCursor c(body);
    const auto preset = c.readString();
    const auto fields = c.offset();
    for (int i = 0; i < 3; ++i) c.finiteFloat();
    const auto mode = c.byte();
    const auto action = c.byte();
    c.boolean();
    if (!c.finished() || mode > 1 || action > 1) return std::nullopt;
    // Clear has no preset dependency. Set must never select an unannounced
    // custom preset or silently turn it into the old client's built-in one.
    if (action == 0 && !preset.empty()) {
        if (protocol < 766) {
            if (preset != "minecraft:aim_assist_default") return std::nullopt;
        } else if (!published || !published->presets.contains(preset)) return std::nullopt;
    }
    if (protocol < 827) body.remove_suffix(1);
    if (protocol < 766) body.remove_prefix(fields);
    return std::string(body);
}

[[nodiscard]] inline std::optional<LegacyAimUpdate> ProjectLegacyAimPresets(
    int protocol, std::string_view body, const LegacyAimCatalog* published,
    const auto& hasItem, const auto& hasActor, int source = 2225) {
    if (!detail::HasLegacyAimAssist(protocol) || protocol < 766 || body.size() < 3 ||
        body.size() > 1024 * 1024) return std::nullopt;
    const auto operation = static_cast<std::uint8_t>(body.back());
    // The first grouped codec can only replace its catalog.
    if (operation > 1 || (protocol == 766 && operation != 0)) return std::nullopt;
    const bool groupedCategories = protocol < 786;
    LegacyAimUpdate update;
    if (operation == 1 && published) update.catalog = *published;
    auto& target = update.body;
    target.reserve(body.size());
    detail::PacketCursor c(body);
    const auto name = [&]() {
        const auto value = c.readString();
        if (value.empty() || value.size() > 256) c.invalidate();
        return value;
    };
    const auto copy = [&](std::size_t begin) {
        target.append(body.substr(begin, c.offset() - begin));
    };
    const auto appendCategoryGroup = [&] {
        constexpr std::string_view group = "magicstar:legacy";
        wire::appendVarUInt32(target, static_cast<std::uint32_t>(group.size()));
        target.append(group);
    };
    const auto categories = c.count(c.var32(), 7);
    if (categories > 1024) return std::nullopt;
    if (groupedCategories) {
        // 766 and 776 resolve preset categories inside a named group. An
        // append with new categories cannot replace our existing group.
        if (operation == 1 && categories != 0) return std::nullopt;
        wire::appendVarUInt32(target, categories == 0 ? 0 : 1);
        if (categories != 0) {
            appendCategoryGroup();
            wire::appendVarUInt32(target, categories);
        }
    } else {
        copy(0);
    }
    for (unsigned i = 0; i < categories && c.valid(); ++i) {
        const auto begin = c.offset();
        update.catalog.categories.emplace(name());
        if (update.catalog.categories.size() > 1024) return std::nullopt;
        for (unsigned list = 0; list < 2; ++list) {
            const auto count = c.count(c.var32(), 5);
            for (unsigned j = 0; j < count && c.valid(); ++j) {
                const auto key = name();
                if (!(list == 0 ? hasActor(key) : detail::KnownAimBlock(key))) return std::nullopt;
                c.skip(4);
            }
        }
        copy(begin);
        // No target catalog binds block tags or entity families. A nonempty
        // unsupported list would change targeting, so skip the whole update.
        if ((source >= 898 && c.var32()) || (source >= 924 && c.var32())) return std::nullopt;
        target.append(protocol >= 924 ? 2 : protocol == 898 ? 1 : 0, '\0');
        const auto defaults = c.offset();
        if (c.boolean()) c.skip(4);
        if (c.boolean()) c.skip(4);
        copy(defaults);
    }
    const auto presets = c.count(c.var32(), 9);
    if (presets > 1024 || (groupedCategories && presets != 0 && update.catalog.categories.empty()))
        return std::nullopt;
    wire::appendVarUInt32(target, presets);
    for (unsigned i = 0; i < presets && c.valid(); ++i) {
        const auto begin = c.offset();
        update.catalog.presets.emplace(name());
        if (update.catalog.presets.size() > 1024) return std::nullopt;
        copy(begin);
        if (groupedCategories) appendCategoryGroup();
        if (source == 819) {
            // The 819 exclusion list combines block and entity identifiers.
            // Only split entries whose directory membership is unambiguous.
            std::string blocks, actors;
            unsigned blockCount{}, actorCount{};
            const auto count = c.count(c.var32(), 1);
            for (unsigned j = 0; j < count && c.valid(); ++j) {
                const auto offset = c.offset();
                const auto key = name();
                const bool block = detail::KnownAimBlock(key);
                if (block == hasActor(key)) return std::nullopt;
                (block ? blocks : actors).append(body.substr(offset, c.offset() - offset));
                ++(block ? blockCount : actorCount);
            }
            wire::appendVarUInt32(target, protocol < 898 ? count : blockCount);
            target.append(blocks);
            if (protocol >= 898) wire::appendVarUInt32(target, actorCount);
            target.append(actors);
        } else {
            const auto blocks = c.count(c.var32(), 1);
            const auto blockStart = c.offset();
            for (unsigned j = 0; j < blocks && c.valid(); ++j)
                if (!detail::KnownAimBlock(name())) return std::nullopt;
            const auto blockEnd = c.offset();
            const auto actors = c.count(c.var32(), 1);
            const auto actorStart = c.offset();
            for (unsigned j = 0; j < actors && c.valid(); ++j)
                if (!hasActor(name())) return std::nullopt;
            // The 1.21.93 vanilla exclusion_list includes both bedrock and arrow.
            wire::appendVarUInt32(target, protocol < 898 ? blocks + actors : blocks);
            target.append(body.substr(blockStart, blockEnd - blockStart));
            if (protocol >= 898) wire::appendVarUInt32(target, actors);
            copy(actorStart);
            if (c.var32() || (source >= 924 && c.var32())) return std::nullopt;
        }
        target.append(protocol >= 924 ? 2 : protocol == 898 ? 1 : 0, '\0');
        const auto liquids = c.count(c.var32(), 1);
        wire::appendVarUInt32(target, liquids);
        for (unsigned j = 0; j < liquids && c.valid(); ++j) {
            auto key = name();
            // The 819 aim preset alone calls bamboo rafts boats. Never
            // register these spellings as alternate inventory identities.
            if (source == 819 && key == "minecraft:bamboo_boat") key = "minecraft:bamboo_raft";
            if (source == 819 && key == "minecraft:bamboo_chest_boat") key = "minecraft:bamboo_chest_raft";
            if (!hasItem(key)) return std::nullopt;
            wire::appendVarUInt32(target, static_cast<std::uint32_t>(key.size()));
            target.append(key);
        }
        const auto settings = c.offset();
        const auto items = c.count(c.var32(), 2);
        for (unsigned j = 0; j < items && c.valid(); ++j)
            if (!hasItem(name()) || !update.catalog.categories.contains(name())) return std::nullopt;
        for (unsigned j = 0; j < 2; ++j)
            if (c.boolean() && !update.catalog.categories.contains(name())) return std::nullopt;
        copy(settings);
    }
    if (c.byte() != operation || !c.finished()) return std::nullopt;
    if (protocol != 766) target.push_back(static_cast<char>(operation));
    return update;
}

} // namespace magicstar::packet_adapters
