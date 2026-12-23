#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "MagicStar/PacketAdapters/P120/P671InventoryDisplay.h"
#include "MagicStar/PacketAdapters/P2225/P2225CreativeContentReader.h"

namespace magicstar::packet_adapters {

struct P671CreativeContentDiagnostics {
    std::uint32_t source_group_count = 0;
    std::uint32_t source_entry_count = 0;
    std::uint32_t retained_entry_count = 0;
    std::uint32_t filtered_entry_count = 0;
};

// Clientbound #145 only. The old client has its own group definitions and
// expects a flat list of creative IDs and Item stacks (not ItemStackWrapper).
// Use the same source and advertised StartGame registries as inventory display.
[[nodiscard]] inline P671InventoryStatus ConvertP2225CreativeContentToP671(
    std::string_view body, std::string& output, const P671InventoryDisplayBinding* binding,
    P671CreativeContentDiagnostics* diagnostics = nullptr) {
    using Status = P671InventoryStatus;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
    detail::P2225InventoryCursor cursor(body);
    struct Visitor {
        const P671InventoryDisplayBinding* binding;
        detail::P2225InventoryWriter entries;
        P671CreativeContentDiagnostics counts;
        std::vector<bool> visible_groups;
        std::vector<std::uint32_t> seen_ids;
        bool invalid_group_index = false;

        void BeginGroups(std::uint32_t count, std::string_view) {
            counts.source_group_count = count;
            visible_groups.reserve(count);
        }
        void Group(const detail::P2225CreativeGroupView& group) {
            // 2225's regular categories are 1-4. A command-only (5) or
            // unrecognized category must not surface as a normal item.
            visible_groups.push_back(group.category >= 1 && group.category <= 4);
        }
        void BeginEntries(std::uint32_t count, std::string_view) {
            counts.source_entry_count = count;
            seen_ids.reserve(count);
        }
        void Entry(const detail::P2225CreativeEntryView& entry) {
            // Even an omitted row must not reuse a published creative ID.
            seen_ids.push_back(entry.creative_network_id);
            const auto ungrouped = entry.group_index == std::numeric_limits<std::uint32_t>::max();
            if (!ungrouped && entry.group_index >= counts.source_group_count) {
                invalid_group_index = true;
                return;
            }
            const auto& item = entry.item;
            if ((!ungrouped && !visible_groups[entry.group_index]) || !binding ||
                item.item_id == 0 || !std::in_range<std::int16_t>(item.item_id) ||
                item.count == 0 || item.metadata != 0 || item.user_data != detail::kP671PlainItemExtra)
                return;

            const auto id = binding->targetId(static_cast<std::int16_t>(item.item_id));
            const auto block = item.block_network_id == 0 ? std::optional{0U}
                : ProjectP2225TerrainToP671(static_cast<std::uint32_t>(item.block_network_id));
            if (!id || !block) return;

            // Retain native IDs and relative order. Do not substitute air
            // for unsupported entries or change stack metadata.
            entries.append(entry.creative_network_id_bytes);
            detail::WriteP671DisplayZigzag(entries, static_cast<std::uint32_t>(*id));
            entries.append(item.count_and_metadata_bytes);
            detail::WriteP671DisplayZigzag(entries, *block);
            entries.append(item.user_data_bytes);
            ++counts.retained_entry_count;
        }
    } visitor{binding, {}, {}, {}, {}, false};

    if (!detail::ReadP2225CreativeContent(cursor, visitor) || visitor.invalid_group_index)
        return Status::Malformed;
    std::sort(visitor.seen_ids.begin(), visitor.seen_ids.end());
    if (std::adjacent_find(visitor.seen_ids.begin(), visitor.seen_ids.end()) != visitor.seen_ids.end())
        return Status::Malformed;

    auto& counts = visitor.counts;
    if (!binding || (counts.source_entry_count != 0 && counts.retained_entry_count == 0))
        return Status::Unsupported;
    counts.filtered_entry_count = counts.source_entry_count - counts.retained_entry_count;
    std::string entries;
    const auto status = visitor.entries.finish(entries);
    if (status != Status::Converted) return status;
    detail::P2225InventoryWriter target;
    target.var32(counts.retained_entry_count);
    target.append(entries);
    const auto written = target.finish(output);
    if (written == Status::Converted && diagnostics) *diagnostics = counts;
    return written;
}

} // namespace magicstar::packet_adapters
