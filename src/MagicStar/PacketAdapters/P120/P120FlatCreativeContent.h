#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/P2168/Data/P2168ItemRegistryData.h"
#include "MagicStar/PacketAdapters/P2225/P2225CreativeContentReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2225/P2225ItemRegistry.h"

namespace magicstar::packet_adapters::detail {

using FlatLegacyCatalogueSha256 = std::optional<std::string> (*)(std::string_view);
struct FlatLegacyCatalogueItem { std::int16_t id; bool component_based; };

// Distinct target profile types give separate bindings. The shared facts
// supply only source IDs from the capture, never that other profile's IDs.
template<class Profile>
class FlatLegacyCatalogueBinding {
public:
    FlatLegacyCatalogueBinding(const FlatLegacyCatalogueBinding&) = delete;
    FlatLegacyCatalogueBinding& operator=(const FlatLegacyCatalogueBinding&) = delete;

    [[nodiscard]] static const FlatLegacyCatalogueBinding* Bind(
        std::string_view nativeRegistry, std::string_view embeddedItems, FlatLegacyCatalogueSha256 sha256) {
        if (!sha256 || nativeRegistry.empty() || nativeRegistry.size() > kItemRegistryBodyBudget ||
            embeddedItems.size() != Profile::EmbeddedSize)
            return nullptr;
        static const auto reference = Profile::EmbeddedItems();
        if (embeddedItems != reference) return nullptr;
        const auto digest = sha256(nativeRegistry);
        if (!digest || *digest != kP2168ItemRegistrySourceSha256) return nullptr;
        static const FlatLegacyCatalogueBinding vanilla;
        return &vanilla;
    }

    [[nodiscard]] std::optional<std::int16_t> targetId(std::int32_t id) const {
        const auto row = std::lower_bound(ids_.begin(), ids_.end(), id,
            [](const auto& match, auto value) { return match.native < value; });
        return row != ids_.end() && row->native == id ? std::optional{row->target} : std::nullopt;
    }

private:
    FlatLegacyCatalogueBinding() {
        ids_.reserve(kP2168ItemRegistryFacts.size());
        for (const auto& native : kP2168ItemRegistryFacts) {
            // Air is not a creative item, and legacy shields have their own
            // extra-data footer even when the ordinary part of it is empty.
            if (!native.source_id || native.name == "minecraft:air" || native.name == "minecraft:shield") continue;
            const auto target = Profile::Find(native.name);
            if (target && target->id != 0 && target->component_based == native.component_based)
                ids_.push_back({native.source_id, target->id});
        }
        std::sort(ids_.begin(), ids_.end(),
            [](const auto& left, const auto& right) { return left.native < right.native; });
    }

    struct Row { std::int16_t native, target; };
    std::vector<Row> ids_;
};

struct FlatLegacyCreativeDiagnostics {
    std::uint32_t source_group_count = 0;
    std::uint32_t source_entry_count = 0;
    std::uint32_t retained_entry_count = 0;
};

// Old #145 envelope: a flat vector of unique creative IDs and ordinary
// Item stacks. ProjectBlock is intentionally profile- and packet-specific.
template<class Profile, class ProjectBlock>
[[nodiscard]] inline P2225InventoryConversionStatus ConvertFlatLegacyCreativeContent(
    std::string_view body, std::string& output, const FlatLegacyCatalogueBinding<Profile>* binding,
    const ProjectBlock& projectBlock, FlatLegacyCreativeDiagnostics* diagnostics) {
    using S = P2225InventoryConversionStatus;
    if (body.size() > kP2225InventoryBodyBudget) return S::TooLarge;

    struct Visitor {
        const FlatLegacyCatalogueBinding<Profile>* binding;
        const ProjectBlock& project;
        P2225InventoryWriter output;
        FlatLegacyCreativeDiagnostics stats;
        std::vector<bool> ordinary_group;
        std::vector<std::uint32_t> seen_ids;
        bool invalid_group = false;

        void BeginGroups(std::uint32_t count, std::string_view) {
            stats.source_group_count = count;
            ordinary_group.reserve(count);
        }
        void Group(const P2225CreativeGroupView& group) {
            ordinary_group.push_back(group.category >= 1 && group.category <= 4);
        }
        void BeginEntries(std::uint32_t count, std::string_view) {
            stats.source_entry_count = count;
            seen_ids.reserve(count);
        }
        void Entry(const P2225CreativeEntryView& entry) {
            seen_ids.push_back(entry.creative_network_id);
            const auto ungrouped = entry.group_index == std::numeric_limits<std::uint32_t>::max();
            if (!ungrouped && entry.group_index >= ordinary_group.size()) {
                invalid_group = true;
                return;
            }
            constexpr std::string_view plain("\0\0\0\0\0\0\0\0\0\0", 10);
            const auto& item = entry.item;
            if (!binding || (!ungrouped && !ordinary_group[entry.group_index]) ||
                !item.count || item.metadata != 0 || item.user_data != plain)
                return;
            const auto id = binding->targetId(item.item_id);
            if (!id) return;
            const auto block = project(static_cast<std::uint32_t>(item.block_network_id));
            if (!block) return;

            output.append(entry.creative_network_id_bytes);
            Zigzag(static_cast<std::uint32_t>(*id));
            output.append(item.count_and_metadata_bytes);
            Zigzag(*block);
            output.append(item.user_data_bytes);
            ++stats.retained_entry_count;
        }
        void Zigzag(std::uint32_t bits) { output.var32((bits << 1) ^ (0U - (bits >> 31))); }
    } visitor{binding, projectBlock, {}, {}, {}, {}, false};

    P2225InventoryCursor cursor(body);
    if (!ReadP2225CreativeContent(cursor, visitor) || visitor.invalid_group) return S::Malformed;
    std::sort(visitor.seen_ids.begin(), visitor.seen_ids.end());
    if (std::adjacent_find(visitor.seen_ids.begin(), visitor.seen_ids.end()) != visitor.seen_ids.end())
        return S::Malformed;
    const auto& stats = visitor.stats;
    if (!binding || (stats.source_entry_count != 0 && stats.retained_entry_count == 0))
        return S::Unsupported; // Not an empty replacement for a nonempty catalogue.

    std::string entries;
    const auto written = visitor.output.finish(entries);
    if (written != S::Converted) return written;
    P2225InventoryWriter packet;
    packet.var32(stats.retained_entry_count);
    packet.append(entries);
    const auto result = packet.finish(output);
    if (result == S::Converted && diagnostics) *diagnostics = stats;
    return result;
}

} // namespace magicstar::packet_adapters::detail
