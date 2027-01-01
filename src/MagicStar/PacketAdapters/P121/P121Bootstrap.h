#pragma once

#include <algorithm>
#include <bitset>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P2225/P2225ItemRegistry.h"
#include "MagicStar/PacketAdapters/P944/P944Biome.h"
#include "MagicStar/PacketAdapters/P975/P975NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P975/P975ResourcePacks.h"
#include "MagicStar/PacketAdapters/P975/P975StartGame.h"

namespace magicstar::packet_adapters {

namespace detail {

[[nodiscard]] inline bool ValidateP121EmbeddedItemRegistry(std::string_view body) {
    if (body.size() > kItemRegistryBodyBudget) return false;
    ResourcePackCursor cursor(body);
    const auto count = cursor.var32();
    if (count == 0 || count > kItemRegistryEntryBudget || !cursor.count(count, 4)) return false;
    std::vector<std::string_view> names;
    names.reserve(count);
    std::bitset<65536> ids;
    for (std::uint32_t i = 0; i < count && cursor.valid(); ++i) {
        const auto name = cursor.string();
        const auto id = cursor.fixed(2);
        cursor.boolean();
        if (name.empty() || id == 0 || ids.test(id)) return false;
        ids.set(id);
        names.push_back(name);
    }
    if (!cursor.complete()) return false;
    std::ranges::sort(names);
    return std::ranges::adjacent_find(names) == names.end();
}

// Bedrock encodes each half of a UUID as a little-endian uint64.
inline std::string P121ResourcePackUuidText(std::string_view uuid) {
    constexpr std::string_view hex = "0123456789abcdef";
    std::string text;
    text.reserve(36);
    for (unsigned i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) text.push_back('-');
        const auto byte = static_cast<unsigned char>(uuid[i ^ 7U]);
        text.push_back(hex[byte >> 4]);
        text.push_back(hex[byte & 15U]);
    }
    return text;
}

inline void AppendP121PackString(std::string& output, std::string_view value) {
    wire::appendVarUInt32(output, static_cast<std::uint32_t>(value.size()));
    output.append(value);
}

[[nodiscard]] inline ResourcePackConversionStatus WriteP121LegacyResourcePacksInfo(
    int protocol, const ResourcePacksInfoView& source, std::string& output) {
    using Status = ResourcePackConversionStatus;
    std::string converted(source.body.substr(0, 3));
    if (protocol < 662) converted.erase(1, 1); // HasAddons appeared in 1.20.70.
    if (protocol <= 712) {
        // The old extra forcing flag has no source counterpart. Required packs
        // retain their separate acceptance flag, and no behavior packs are sent.
        converted.append(3, '\0');
    }
    converted.push_back(static_cast<char>(source.pack_count));
    converted.push_back(static_cast<char>(source.pack_count >> 8));

    const auto packs = source.body.substr(source.packs_offset);
    ResourcePackCursor cursor(packs);
    std::string urls;
    std::uint32_t url_count = 0;
    for (std::uint32_t i = 0; i < source.pack_count; ++i) {
        const auto uuid_offset = cursor.offset();
        cursor.skip(16);
        const auto uuid = P121ResourcePackUuidText(packs.substr(uuid_offset, 16));
        AppendP121PackString(converted, uuid);

        const auto start = cursor.offset();
        const auto version = cursor.string();
        cursor.skip(8);
        for (unsigned field = 0; field < 3; ++field) cursor.string();
        cursor.boolean();
        const auto addon_offset = cursor.offset();
        cursor.boolean();
        cursor.boolean();
        const auto url_offset = cursor.offset();
        const auto url = cursor.string();
        if (protocol >= 712) {
            const auto end = protocol >= 748 ? cursor.offset() : url_offset;
            converted.append(packs.substr(start, end - start));
        } else {
            converted.append(packs.substr(start, addon_offset - start));
            converted.push_back(packs[addon_offset + 1]); // RTX flag follows the omitted addon flag.
        }
        if (protocol >= 618 && protocol < 748 && !url.empty()) {
            std::string id_version(uuid);
            id_version.push_back('_');
            id_version.append(version);
            AppendP121PackString(urls, id_version);
            AppendP121PackString(urls, url);
            ++url_count;
        }
        if (converted.size() + urls.size() > kResourcePackBodyBudget) return Status::CapacityExceeded;
    }
    if (protocol >= 618 && protocol < 748) {
        wire::appendVarUInt32(converted, url_count);
        converted.append(urls);
    }
    if (converted.size() > kResourcePackBodyBudget) return Status::CapacityExceeded;
    output.swap(converted);
    return Status::Converted;
}

} // namespace detail

[[nodiscard]] inline bool ConvertPreResinTrimData(std::string_view body, std::string& output,
    const P975NativeIdentifierPolicy& identifiers, int protocol = 685) {
    if (body.size() > 8U * 1024U * 1024U) return false;
    detail::StartGameCursor cursor(body);
    const auto patterns = cursor.count(cursor.var32(), 2);
    std::string patternRows;
    std::uint32_t retained = 0;
    for (std::uint32_t i = 0; i < patterns && cursor.valid(); ++i) {
        const auto offset = cursor.offset();
        const auto item = cursor.readString();
        const auto pattern = cursor.readString();
        if (protocol < 671 && ((pattern == "flow" && item == "minecraft:flow_armor_trim_smithing_template") ||
                               (pattern == "bolt" && item == "minecraft:bolt_armor_trim_smithing_template"))) continue;
        ++retained;
        patternRows.append(body.substr(offset, cursor.offset() - offset));
    }
    const auto materials = cursor.count(cursor.var32(), 3);
    const auto begin = cursor.offset();
    std::size_t removedBegin = 0, removedEnd = 0;
    for (std::uint32_t i = 0; i < materials && cursor.valid(); ++i) {
        const auto start = cursor.offset();
        const auto name = cursor.readString();
        cursor.string();
        const auto item = cursor.readString();
        if (name == "resin" && item == "minecraft:resin_brick") {
            if (removedBegin) return false;
            removedBegin = start;
            removedEnd = cursor.offset();
        }
    }
    if (!cursor.finished()) return false;
    std::string projected;
    wire::appendVarUInt32(projected, retained);
    projected.append(patternRows);
    wire::appendVarUInt32(projected, materials - (removedBegin ? 1U : 0U));
    if (removedBegin) projected.append(body.substr(begin, removedBegin - begin));
    projected.append(body.substr(removedBegin ? removedEnd : begin));
    // Keep the target registry authoritative for every remaining pattern and material.
    if (!ValidateP975NativeBootstrapBody(302, projected, identifiers)) return false;
    output.swap(projected);
    return true;
}

// Use the already projected registry so StartGame advertises the same IDs as
// inventory and gameplay. The old inline entries have no version or NBT.
[[nodiscard]] inline ItemRegistryStatus BuildP121EmbeddedItemRegistry(
    std::string_view registry, std::string& output,
    std::optional<std::span<const std::int16_t>> component_based_items = std::nullopt) {
    std::vector<detail::P2225ItemRegistryEntryView> entries;
    const auto status = detail::ReadP2225ItemRegistry(registry, entries);
    if (status != ItemRegistryStatus::Converted) return status;
    if (entries.empty()) return ItemRegistryStatus::Malformed;
    std::string converted;
    wire::appendVarUInt32(converted, static_cast<std::uint32_t>(entries.size()));
    for (const auto& entry : entries) {
        if (entry.name.empty() || entry.item_id == 0) return ItemRegistryStatus::Malformed;
        wire::appendVarUInt32(converted, static_cast<std::uint32_t>(entry.name.size()));
        converted.append(entry.name);
        const auto id = static_cast<std::uint16_t>(entry.item_id);
        converted.push_back(static_cast<char>(id));
        converted.push_back(static_cast<char>(id >> 8));
        const bool component_based = component_based_items
            ? std::ranges::binary_search(*component_based_items, entry.item_id)
            : entry.component_based;
        converted.push_back(static_cast<char>(component_based));
    }
    output.swap(converted);
    return ItemRegistryStatus::Converted;
}

[[nodiscard]] inline StartGameConversionStatus ConvertP2225VanillaStartGameToP121(
    std::string_view body, std::string& output, P975StartGameSourceMetadata& source,
    int protocol, P975DefinitionSha256 sha256 = nullptr, std::string_view embedded_items = {}) {
    using Layout = detail::LegacyStartGameLayout;
    Layout layout;
    switch (protocol) {
        case 685: case 686: case 712: case 729: case 748: case 766:
            if (!detail::ValidateP121EmbeddedItemRegistry(embedded_items))
                return StartGameConversionStatus::UnsupportedWorld;
            layout = Layout::P685;
            break;
        case 776: layout = Layout::P776; break;
        case 786: case 800: layout = Layout::P786; break;
        case 818: case 819: layout = Layout::P818; break;
        case 827: case 844: layout = Layout::P121OptionalExperiments; break;
        case 859: case 860: layout = Layout::P859; break;
        case 898: layout = Layout::P898; break;
        default: return StartGameConversionStatus::UnsupportedWorld;
    }
    // A zero checksum is the documented client sentinel. Terrain remains in
    // canonical hash mode and the converter still verifies the source profile.
    return ConvertP2225StartGameToP975Vanilla(body, output, source, {0, false}, sha256, layout, embedded_items);
}

[[nodiscard]] inline ResourcePackConversionStatus ConvertP2225ResourcePacksInfoToP121(
    int protocol, std::string_view body, std::string& output) {
    using Status = ResourcePackConversionStatus;
    if (P121BootstrapFor(protocol) == P121BootstrapLayout::Unreviewed) return Status::InvalidBody;
    if (protocol >= 818) return ConvertP2225ResourcePacksInfoToP975(body, output);
    if (body.size() > kResourcePackBodyBudget) return Status::CapacityExceeded;
    const auto view = ReadResourcePacksInfo(body);
    if (!view || view->pack_count > 65535) return Status::InvalidBody;
    if (protocol < 766) return detail::WriteP121LegacyResourcePacksInfo(protocol, *view, output);
    std::string converted(body.substr(0, 3));
    converted.append(body.substr(4, view->count_offset - 4));
    converted.push_back(static_cast<char>(view->pack_count));
    converted.push_back(static_cast<char>(view->pack_count >> 8));
    converted.append(body.substr(view->packs_offset));
    output.swap(converted);
    return Status::Converted;
}

[[nodiscard]] inline ResourcePackConversionStatus ConvertP2225ResourcePackStackToP121(
    int protocol, std::string_view body, std::string& output) {
    using Status = ResourcePackConversionStatus;
    const auto layout = P121BootstrapFor(protocol);
    if (layout == P121BootstrapLayout::Unreviewed) return Status::InvalidBody;
    if (layout == P121BootstrapLayout::Snow) return ConvertP2225ResourcePackStackToP975(body, output);
    if (body.size() >= kResourcePackBodyBudget) return Status::CapacityExceeded;
    if (!ReadResourcePackStack(body)) return Status::InvalidBody;
    // The native stack only advertises downloadable resource packs.
    std::string converted(body);
    converted.insert(1, 1, '\0');
    output.swap(converted);
    return Status::Converted;
}

[[nodiscard]] inline P944BiomeStatus ConvertP2225ServerBiomesToP121(
    int protocol, std::string_view body, std::string& output) {
    using Status = P944BiomeStatus;
    const auto layout = P121BootstrapFor(protocol);
    if (layout == P121BootstrapLayout::Unreviewed) return Status::Malformed;
    switch (layout) {
        case P121BootstrapLayout::LegacyNbt:
            return detail::ConvertP2225ServerBiomes<detail::LegacyBiomeClimate::Nbt>(body, output);
        case P121BootstrapLayout::OptionalBiomeId:
            return detail::ConvertP2225ServerBiomes<detail::LegacyBiomeClimate::SporesOptionalId>(body, output);
        case P121BootstrapLayout::SporesWithDeathTick:
            return detail::ConvertP2225ServerBiomes<detail::LegacyBiomeClimate::Spores>(body, output);
        default:
            return ConvertP2225ServerBiomesToP944(body, output);
    }
}

} // namespace magicstar::packet_adapters
