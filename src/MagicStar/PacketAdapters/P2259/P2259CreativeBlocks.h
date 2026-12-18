#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225CreativeContentReader.h"
#include "MagicStar/PacketAdapters/P2259/P2259BlockItems.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace magicstar::packet_adapters::p2259 {

[[nodiscard]] inline bool ProjectCreativeBlocks(std::string_view body, std::string& output) {
    if (body.size() > kP2225InventoryBodyBudget) return false;

    struct Catalog {
        detail::P2225InventoryWriter groups, entries;
        std::vector<std::uint32_t> creativeIds;
        std::uint32_t groupCount = 0;
        std::uint32_t retained = 0;

        void BeginGroups(std::uint32_t count, std::string_view bytes) {
            groupCount = count;
            groups.append(bytes);
        }
        void Group(const detail::P2225CreativeGroupView& group) {
            if (group.category > 6) groups.unsupported();
            groups.append(group.category_bytes);
            groups.append(group.name_bytes);
            // An empty modern Item keeps every later group at its original index.
            if (!implementation::AppendCatalogItem(groups, group.icon))
                groups.append(std::string_view("\0\0\0\0\0\0", 6));
        }
        void BeginEntries(std::uint32_t count, std::string_view) { creativeIds.reserve(count); }
        void Entry(const detail::P2225CreativeEntryView& entry) {
            if (entry.group_index >= groupCount) entries.unsupported();
            creativeIds.push_back(entry.creative_network_id);
            // Creative take requests refer to BDS's IDs, even across gaps left by filtered items.
            if (!implementation::AppendCatalogItem(entries, entry.item, entry.creative_network_id_bytes)) return;
            entries.append(entry.group_index_bytes);
            ++retained;
        }
    } catalog;

    detail::P2225InventoryCursor cursor(body);
    if (!detail::ReadP2225CreativeContent(cursor, catalog)) return false;
    std::ranges::sort(catalog.creativeIds);
    if (std::ranges::adjacent_find(catalog.creativeIds) != catalog.creativeIds.end()) return false;

    using Status = P2225InventoryConversionStatus;
    std::string entries;
    if (catalog.entries.finish(entries) != Status::Converted) return false;
    catalog.groups.var32(catalog.retained);
    catalog.groups.append(entries);
    return catalog.groups.finish(output) == Status::Converted;
}

} // namespace magicstar::packet_adapters::p2259
