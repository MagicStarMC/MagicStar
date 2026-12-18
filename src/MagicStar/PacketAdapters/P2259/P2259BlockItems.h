#pragma once

#include "MagicStar/PacketAdapters/Common/AdapterContract.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2225/P2225SoundReader.h"
#include "MagicStar/PacketAdapters/P2259/P2259TerrainData.h"
#include "MagicStar/PacketAdapters/Preview/PreviewInventoryModel.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters::p2259 {

[[nodiscard]] constexpr bool HandlesBlockItems(PacketId id) {
    return id == 25 || id == 31 || id == 32 || id == 49 || id == 50 || id == 123;
}

[[nodiscard]] inline std::optional<std::uint32_t> ProjectExactBlock(std::uint32_t source) {
    if (auto row = FindBlockProjectionRow(detail::kP2259TerrainReplacements, source)) {
        // Only terrain may display disc_press as a jukebox. The real jukebox is shared.
        if (row->target == 0x5fb247a6U) return std::nullopt;
        return row->target;
    }
    if (detail::findP2225BlockProjectionRow(source)) return source;
    return std::nullopt;
}

[[nodiscard]] inline bool ProjectLevelEvent(std::string_view body, std::string& output) {
    // Two signed VarInts and three fixed-width coordinates.
    if (body.size() > 22) return false;
    detail::P2225InventoryCursor cursor(body);
    const auto event = cursor.signed32();
    for (unsigned axis = 0; axis < 3; ++axis) {
        const auto component = cursor.take(4);
        if (!cursor.valid() || !std::isfinite(std::bit_cast<float>(wire::little32(component)))) return false;
    }
    const auto prefix = cursor.since(0);
    const auto bits = std::bit_cast<std::uint32_t>(cursor.signed32());
    if (!cursor.finished()) return false;
    if (event == 2001 || event == 2021) {
        const auto target = ProjectExactBlock(bits);
        if (!target) return false;
        if (*target != bits) {
            std::string projected(prefix);
            wire::appendVarUInt32(projected, (*target << 1) ^ (0U - (*target >> 31)));
            output.swap(projected);
            return true;
        }
    }
    output.assign(body);
    return true;
}

[[nodiscard]] inline std::optional<std::uint32_t> ResolveNativeBlock(std::uint32_t target) {
    // The real jukebox stays a jukebox. No terrain alias may become an inventory item.
    for (const auto& row : detail::kP2259TerrainReplacements)
        if (row.target == target && target != 0x5fb247a6U) return row.source;
    if (ProjectExactBlock(target) == target) return target;
    return std::nullopt;
}

[[nodiscard]] inline bool ProjectBlockSound(std::string_view body, std::string& output, auto mapBlock) {
    detail::P2225LevelSoundEventView sound;
    if (detail::ReadP2225LevelSoundEvent(body, sound) != SoundConversionStatus::Converted) return false;
    if (!detail::IsBlockSound(sound.sound_name) || sound.extra_data == -1 || sound.extra_data == 0) {
        output.assign(body);
        return true;
    }
    return detail::ProjectLevelSoundBlockId(body, sound, output, mapBlock);
}

namespace implementation {
// Recipe results and creative entries use Item with a signed block VarInt.
// A missing mapping omits the enclosing entry, including its optional prefix.
[[nodiscard]] inline bool AppendCatalogItem(detail::P2225InventoryWriter& writer, const P2225ItemView& item,
                                            std::string_view prefix = {}) {
    const auto source = std::bit_cast<std::uint32_t>(item.block_network_id);
    if (source && !item.item_id) writer.unsupported();
    const auto target = source ? ProjectExactBlock(source) : std::optional<std::uint32_t>{0};
    if (!target) return false;

    writer.append(prefix);
    if (*target == source) {
        writer.append(item.raw_bytes);
    } else {
        writer.append(item.item_id_bytes);
        writer.append(item.count_and_metadata_bytes);
        writer.var32((*target << 1) ^ (0U - (*target >> 31)));
        writer.append(item.user_data_bytes);
    }
    return true;
}

[[nodiscard]] inline bool RewriteBlockItems(
    PacketId id, std::string_view body, std::string& output, auto mapBlock, std::uint64_t recipient) {
    using Status = P2225InventoryConversionStatus;
    using Layout = detail::P2225EquipmentLayout;
    if (body.size() > kP2225InventoryBodyBudget) return false;

    detail::P2225InventoryWriter writer;
    const auto append = [&](std::string_view bytes) {
        writer.append(bytes);
        return Status::Converted;
    };
    const auto project = [&](const P2225ItemInstanceNewView& item) {
        if (!item.block_network_id) return append(item.raw_bytes);
        const auto target = mapBlock(item.block_network_id);
        if (!target) return Status::Unsupported;
        if (*target == item.block_network_id) return append(item.raw_bytes);
        writer.append(item.prefix_bytes);
        writer.append(item.stack_network_id_bytes);
        writer.var32(*target);
        return append(item.user_data_bytes);
    };
    switch (id) {
    case 31:
    case 32: {
        const auto layout = id == 31 ? Layout::HeldItem : Layout::Armor;
        const auto remote = detail::IsRemoteEquipment(body, recipient);
        const auto equipment = [&](const P2225ItemInstanceNewView& item) {
            const auto status = project(item);
            // Dropping a remote update leaves the previous item visible. Clear only
            // known source states that cannot be represented, as in AddPlayer.
            if (status == Status::Unsupported && remote && item.item_id && item.count &&
                detail::findP2225BlockProjectionRow(item.block_network_id)) return append(kEmptyNetworkItem);
            return status;
        };
        if (detail::VisitP2225Equipment(body, layout, append, equipment) != Status::Converted) return false;
        break;
    }
    case 49: {
        detail::P2225InventoryCursor cursor(body);
        const auto status = detail::VisitP2225InventoryContent(
            cursor, [&](std::uint32_t, std::uint32_t) { return append(cursor.since(0)); }, project,
            [&](const P2225FullContainerNameView& container) {
                if (container.name > preview_inventory::kLastSharedContainer) return Status::Unsupported;
                return append(container.raw_bytes);
            });
        if (status != Status::Converted || !cursor.finished()) return false;
        break;
    }
    case 50: {
        P2225InventorySlotView slot;
        if (!ReadP2225InventorySlot(body, slot) ||
            (slot.container && slot.container->name > preview_inventory::kLastSharedContainer)) return false;
        writer.append(slot.header_bytes);
        for (const auto& item : slot.items())
            if (project(item) != Status::Converted) return false;
        break;
    }
    default: return false;
    }
    return writer.finish(output) == Status::Converted;
}
} // namespace implementation

[[nodiscard]] inline bool ProjectBlockItems(
    PacketId id, std::string_view body, std::string& output, std::uint64_t recipient = 0) {
    if (id == 25) return ProjectLevelEvent(body, output);
    if (id == 123) return ProjectBlockSound(body, output, ProjectExactBlock);
    return implementation::RewriteBlockItems(id, body, output, ProjectExactBlock, recipient);
}

[[nodiscard]] inline bool ProjectHeldSelection(
    std::string_view body, std::uint64_t runtime, std::string& output) {
    std::size_t offset = 0;
    if (!runtime || wire::readVarUInt<std::uint64_t>(body, offset) != runtime) return false;
    return implementation::RewriteBlockItems(31, body, output, ResolveNativeBlock, 0);
}

} // namespace magicstar::packet_adapters::p2259
