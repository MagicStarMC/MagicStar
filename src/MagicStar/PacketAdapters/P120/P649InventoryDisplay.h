#pragma once

#include "MagicStar/PacketAdapters/P120/P120OrdinaryInventoryDisplay.h"
#include "MagicStar/PacketAdapters/P120/P649CreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P649Terrain.h"

namespace magicstar::packet_adapters {
namespace detail {

struct P649InventoryDisplayProfile {
    using Binding = P649CatalogueBinding;
    static constexpr std::int16_t ShieldId = [] {
        for (const auto& row : kP649BdsItemFacts)
            if (row.identity.name == "minecraft:shield") return row.identity.item_id;
        return std::int16_t{0};
    }();

    [[nodiscard]] static std::optional<std::uint32_t> ProjectBlock(std::uint32_t sourceId) {
        const auto ordinal = ProjectP2225TerrainToP649(sourceId, P649TerrainNetworkIds::PaletteOrdinals);
        // Item footer zero is the absent block sentinel, unlike #21. Never
        // make an actual nonzero native block disappear as "no block".
        if (!ordinal || *ordinal == 0) return std::nullopt;
        return ordinal;
    }
};
static_assert(P649InventoryDisplayProfile::ShieldId == 358);

} // namespace detail

// Outbound only; the same authenticated generation must already have
// received the ordinal-mode #11 and matching #162 used by this binding.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225InventoryContentToP649(
    std::string_view body, std::string& output, const P649CatalogueBinding* binding,
    P649TerrainNetworkIds publishedMode) {
    if (publishedMode != P649TerrainNetworkIds::PaletteOrdinals)
        return P2225InventoryConversionStatus::Unsupported;
    return detail::ConvertP120OrdinaryInventoryContent<detail::P649InventoryDisplayProfile>(
        body, output, binding);
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225InventorySlotToP649(
    std::string_view body, std::string& output, const P649CatalogueBinding* binding,
    P649TerrainNetworkIds publishedMode) {
    if (publishedMode != P649TerrainNetworkIds::PaletteOrdinals)
        return P2225InventoryConversionStatus::Unsupported;
    return detail::ConvertP120OrdinaryInventorySlot<detail::P649InventoryDisplayProfile>(
        body, output, binding);
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225EquipmentToP649(
    std::uint32_t packetId, std::string_view body, std::string& output,
    const P649CatalogueBinding* binding, std::uint64_t announcedRuntimeId,
    P649TerrainNetworkIds publishedMode) {
    if (publishedMode != P649TerrainNetworkIds::PaletteOrdinals)
        return P2225InventoryConversionStatus::Unsupported;
    return detail::ConvertP120OrdinaryEquipment<detail::P649InventoryDisplayProfile>(
        packetId, body, output, binding, announcedRuntimeId);
}

} // namespace magicstar::packet_adapters
