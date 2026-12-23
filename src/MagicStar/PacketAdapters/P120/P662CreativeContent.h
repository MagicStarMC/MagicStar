#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/P120/P662ItemIdentity.h"
#include "MagicStar/PacketAdapters/P120/P662Terrain.h"
#include "MagicStar/PacketAdapters/P2168/Data/P2168ItemRegistryData.h"
#include "MagicStar/PacketAdapters/P2225/P2225CreativeContentReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2225/P2225ItemRegistry.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP662CreativeContentPacketId = 145;
using P662CatalogueSha256 = std::optional<std::string> (*)(std::string_view);

class P662CatalogueBinding {
public:
    P662CatalogueBinding(const P662CatalogueBinding&) = delete;
    P662CatalogueBinding& operator=(const P662CatalogueBinding&) = delete;

    [[nodiscard]] std::optional<std::int16_t> targetId(std::int32_t nativeId) const {
        const auto row = std::lower_bound(ids_.begin(), ids_.end(), nativeId,
            [](const auto& match, auto id) { return match.native < id; });
        return row != ids_.end() && row->native == nativeId
            ? std::optional{row->old} : std::nullopt;
    }

private:
    friend const P662CatalogueBinding* BindP662VanillaCatalogue(
        std::string_view, std::string_view, P662CatalogueSha256);

    P662CatalogueBinding() {
        ids_.reserve(detail::kP662BdsItemFacts.size());
        for (const auto& source : detail::kP2168ItemRegistryFacts) {
            // Only the names/IDs from the captured 2225 registry are used here.
            // Its P2168 destination IDs have no meaning for protocol 662.
            const auto* target = detail::FindP662BdsItemFact(source.name);
            if (target && target->pmmp_id_agrees && source.source_id != 0 &&
                target->identity.item_id != 0 && source.name != "minecraft:air" &&
                target->component_based == source.component_based) {
                ids_.push_back({source.source_id, target->identity.item_id});
            }
        }
        std::sort(ids_.begin(), ids_.end(),
            [](const auto& left, const auto& right) { return left.native < right.native; });
    }

    struct Row { std::int16_t native, old; };
    std::vector<Row> ids_;
};

// Exact native #162 item registry and the 662 item field sent in #11. The
// caller must obtain both from the same authenticated connection generation,
// and publish the corresponding 662 #162 components before this catalogue.
[[nodiscard]] inline const P662CatalogueBinding* BindP662VanillaCatalogue(
    std::string_view nativeRegistry, std::string_view embeddedItems, P662CatalogueSha256 sha256) {
    if (!sha256 || nativeRegistry.empty() || nativeRegistry.size() > kItemRegistryBodyBudget ||
        embeddedItems.size() != detail::kP662BdsReferenceBodySize)
        return nullptr;
    static const auto reference = BuildP662BdsReferenceEmbeddedItemRegistry();
    if (embeddedItems != reference) return nullptr;
    const auto digest = sha256(nativeRegistry);
    if (!digest || *digest != detail::kP2168ItemRegistrySourceSha256) return nullptr;
    static const P662CatalogueBinding exactVanilla;
    return &exactVanilla;
}

struct P662CreativeContentDiagnostics {
    std::uint32_t source_groups = 0;
    std::uint32_t source_entries = 0;
    std::uint32_t retained_entries = 0;
};

// Clientbound #145. 662 uses a flat vector of original creative network IDs
// and ordinary Item stacks, with neither group fields nor stack-network IDs.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CreativeContentToP662(
    std::string_view body, std::string& output, const P662CatalogueBinding* binding,
    P662CreativeContentDiagnostics* diagnostics = nullptr) {
    using Status = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;

    struct Visitor {
        const P662CatalogueBinding* binding;
        detail::P2225InventoryWriter entries;
        P662CreativeContentDiagnostics counts;
        std::vector<bool> visible_groups;
        std::vector<std::uint32_t> seen_ids;
        bool invalid_group = false;

        void BeginGroups(std::uint32_t count, std::string_view) {
            counts.source_groups = count;
            visible_groups.reserve(count);
        }
        void Group(const detail::P2225CreativeGroupView& group) {
            visible_groups.push_back(group.category >= 1 && group.category <= 4);
        }
        void BeginEntries(std::uint32_t count, std::string_view) {
            counts.source_entries = count;
            seen_ids.reserve(count);
        }
        void Entry(const detail::P2225CreativeEntryView& entry) {
            seen_ids.push_back(entry.creative_network_id);
            const bool ungrouped = entry.group_index == std::numeric_limits<std::uint32_t>::max();
            if (!ungrouped && entry.group_index >= visible_groups.size()) {
                invalid_group = true;
                return;
            }
            const auto& item = entry.item;
            constexpr std::string_view plainExtra("\0\0\0\0\0\0\0\0\0\0", 10);
            if (!binding || (!ungrouped && !visible_groups[entry.group_index]) ||
                !item.count || item.metadata != 0 || item.user_data != plainExtra)
                return;
            const auto id = binding->targetId(item.item_id);
            const auto block = item.block_network_id == 0 ? std::optional{0U}
                : ProjectP2225TerrainToP662(static_cast<std::uint32_t>(item.block_network_id));
            if (!id || !block) return;

            // Leave opaque fields unbound rather than replacing unknown items
            // with air, renumbering entries, or reintroducing omitted groups.
            entries.append(entry.creative_network_id_bytes);
            Zigzag(static_cast<std::uint32_t>(*id));
            entries.append(item.count_and_metadata_bytes);
            Zigzag(*block);
            entries.append(item.user_data_bytes);
            ++counts.retained_entries;
        }
        void Zigzag(std::uint32_t bits) { entries.var32((bits << 1) ^ (0U - (bits >> 31))); }
    } visitor{binding, {}, {}, {}, {}, false};

    detail::P2225InventoryCursor cursor(body);
    if (!detail::ReadP2225CreativeContent(cursor, visitor) || visitor.invalid_group)
        return Status::Malformed;
    std::sort(visitor.seen_ids.begin(), visitor.seen_ids.end());
    if (std::adjacent_find(visitor.seen_ids.begin(), visitor.seen_ids.end()) != visitor.seen_ids.end())
        return Status::Malformed;

    const auto& counts = visitor.counts;
    if (!binding || (counts.source_entries != 0 && counts.retained_entries == 0))
        return Status::Unsupported; // Never turn a nonempty native catalogue into an empty replacement.
    std::string entries;
    const auto status = visitor.entries.finish(entries);
    if (status != Status::Converted) return status;
    detail::P2225InventoryWriter target;
    target.var32(counts.retained_entries);
    target.append(entries);
    const auto written = target.finish(output);
    if (written == Status::Converted && diagnostics) *diagnostics = counts;
    return written;
}

} // namespace magicstar::packet_adapters
