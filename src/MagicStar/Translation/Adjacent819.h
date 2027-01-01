#pragma once

#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225CreativeContentReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225ItemRegistry.h"
#include "MagicStar/PacketAdapters/P975/P975Item.h"
#include "MagicStar/Translation/InventoryOutput.h"
#include "MagicStar/Translation/Route.h"

namespace magicstar::translation::adjacent819 {

// 819 assigns the new disc the old sound sentinel. It has no equivalent
// in 818. Keep all other BDS item IDs and creative network IDs unchanged.
inline constexpr std::int16_t disc = 805;

inline Action sound(std::string_view body) {
    std::size_t cursor{};
    auto id = packet_adapters::wire::readVarUInt<std::uint32_t>(body, cursor);
    if (!id) return Action::Malformed;
    return *id < 561 ? Action::Pass : Action::Omit;
}

inline Delivery registry(Frame frame) {
    using namespace packet_adapters;
    std::vector<detail::P2225ItemRegistryEntryView> entries;
    if (detail::ReadP2225ItemRegistry(frame.body, entries) != ItemRegistryStatus::Converted)
        return {Action::Malformed};
    auto removed = std::ranges::find(entries, disc, &detail::P2225ItemRegistryEntryView::item_id);
    if (entries.size() < 2 || removed == entries.end() || removed->name != "minecraft:music_disc_lava_chicken")
        return {Action::Unsupported};
    std::string output;
    wire::appendVarUInt32(output, static_cast<std::uint32_t>(entries.size() - 1));
    for (auto const& entry : entries)
        if (entry.item_id != disc) output.append(entry.raw_entry);
    return Delivery::replace(162, output);
}

inline Delivery creative(Frame frame) {
    using namespace packet_adapters;
    struct Filter {
        std::string directory, rows;
        std::uint32_t groups{}, count{};
        bool valid = true;
        void BeginGroups(std::uint32_t size, std::string_view raw) {
            groups = size;
            directory.append(raw);
        }
        void Group(const detail::P2225CreativeGroupView& group) {
            directory.append(group.category_bytes).append(group.name_bytes);
            if (group.icon.item_id == disc) directory.push_back(0);
            else directory.append(group.icon.raw_bytes);
        }
        void BeginEntries(std::uint32_t, std::string_view) {}
        void Entry(const detail::P2225CreativeEntryView& entry) {
            if (!entry.creative_network_id || !entry.item.item_id || entry.group_index >= groups) valid = false;
            if (entry.item.item_id == disc) return;
            ++count;
            rows.append(entry.creative_network_id_bytes).append(entry.item.raw_bytes).append(entry.group_index_bytes);
        }
    } filter;
    if (frame.body.size() > kP2225InventoryBodyBudget) return {Action::Malformed};
    detail::P2225InventoryCursor in(frame.body);
    if (!detail::ReadP2225CreativeContent(in, filter, CatalogWire::Classic) || !filter.valid)
        return {Action::Malformed};
    wire::appendVarUInt32(filter.directory, filter.count);
    filter.directory.append(filter.rows);
    if (filter.directory == frame.body) return {Action::Pass};
    return Delivery::replace(145, filter.directory);
}

// 818 registers minecraft:unknown (-305, state -2). Preserve the server's
// stack ID, count and extra data without creating an inverse item alias.
inline Delivery stacks(Frame frame) {
    using namespace packet_adapters;
    if (frame.body.size() > kP2225InventoryBodyBudget) return {Action::Malformed};
    detail::P2225InventoryCursor in(frame.body);
    detail::P2225InventoryWriter out;
    size_t copied = 0;
    auto item = [&] {
        auto start = in.offset();
        P2225ItemInstanceNewView stack;
        if (!detail::ReadP975LegacyItem(in, stack)) return false;
        if (stack.item_id != disc) return true;
        out.append(frame.body.substr(copied, start - copied));
        detail::P975Signed32(out, -305);
        out.append(stack.count_bytes);
        out.zero();
        if (stack.has_stack_network_id) {
            out.one();
            out.append(stack.stack_network_id_bytes);
        } else out.zero();
        detail::P975Signed32(out, -2);
        out.append(stack.user_data_bytes);
        copied = in.offset();
        return true;
    };
    auto runtime = [&] {
        auto offset = in.offset();
        if (!in.valid() || !wire::readVarUInt<std::uint64_t>(frame.body, offset)) return false;
        in.take(offset - in.offset());
        return in.valid();
    };
    switch (frame.id) {
    case 49: {
        in.var32();
        const auto count = in.var32();
        if (count > 65536 || !in.countFits(count, 1)) return {Action::Malformed};
        for (std::uint32_t i = 0; i < count; ++i)
            if (!item()) return {Action::Malformed};
        if (!detail::ReadP2225FullContainerName(in) || !item()) return {Action::Malformed};
        break;
    }
    case 50:
        in.var32();
        in.var32();
        if (!detail::ReadP2225FullContainerName(in) || !item() || !item()) return {Action::Malformed};
        break;
    case 31: case 32:
        if (!runtime()) return {Action::Malformed};
        for (int i = 0; i < (frame.id == 31 ? 1 : 5); ++i)
            if (!item()) return {Action::Malformed};
        if (frame.id == 31) in.take(3);
        break;
    case 12:
        in.take(16);
        in.slice();
        if (!runtime()) return {Action::Malformed};
        in.slice();
        in.take(36);
        if (!item()) return {Action::Malformed};
        break;
    case 15:
        if (!runtime() || !runtime() || !item()) return {Action::Malformed};
        break;
    default: return {Action::Unsupported};
    }
    // Actor metadata follows the item and has the same layout on both builds.
    if (frame.id != 12 && frame.id != 15 && !in.finished()) return {Action::Malformed};
    if (!copied) return {Action::Pass};
    out.append(frame.body.substr(copied));
    std::string body;
    if (out.finish(body) != P2225InventoryConversionStatus::Converted) return {Action::Unsupported};
    return Delivery::replace(frame.id, body);
}

// Block actors store the item by name. Restrict the substitution to Item.Name
// so that custom names, lore and unrelated strings survive byte-for-byte.
inline Delivery blockActor(Frame frame) {
    using namespace packet_adapters::detail;
    constexpr std::string_view name = "minecraft:music_disc_lava_chicken";
    if (frame.body.find(name) == std::string_view::npos) return {Action::Pass};
    PacketCursor cursor(frame.body);
    for (int i = 0; i < 3; ++i) cursor.var32();
    NetworkNbtValueView root;
    if (!ReadNetworkNbtCompoundView(cursor, frame.body, root) || !cursor.finished()) return {Action::Malformed};
    std::string_view replace;
    const bool valid = VisitNetworkNbtFields(root, [&](std::string_view field, NetworkNbtValueView item) {
        if (field != "Item" || item.type != 10) return true;
        return VisitNetworkNbtFields(item, [&](std::string_view key, NetworkNbtValueView value) {
            if (key == "Name" && value.type == 8 && PacketCursor(value.payload).readString() == name) {
                if (!replace.empty()) return false;
                replace = value.payload;
            }
            return true;
        });
    });
    if (!valid) return {Action::Malformed};
    if (replace.empty()) return {Action::Pass};
    const auto offset = static_cast<size_t>(replace.data() - frame.body.data());
    std::string body(frame.body.substr(0, offset));
    constexpr std::string_view placeholder = "minecraft:unknown";
    packet_adapters::wire::appendVarUInt32(body, placeholder.size());
    body.append(placeholder).append(frame.body.substr(offset + replace.size()));
    return Delivery::replace(frame.id, body);
}

inline Delivery outbound(Frame frame) {
    switch (frame.id) {
    case 12: case 15: case 31: case 32: case 49: case 50: return stacks(frame);
    case 56: return blockActor(frame);
    case 123: return {sound(frame.body)};
    case 145: return creative(frame);
    case 162: return registry(frame);
    default: return {Action::Pass};
    }
}
} // namespace magicstar::translation::adjacent819
