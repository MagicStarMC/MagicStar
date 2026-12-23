#pragma once

#include "MagicStar/PacketAdapters/P120/P120OrdinaryInventoryDisplay.h"
#include "MagicStar/PacketAdapters/P120/P630CreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P630Terrain.h"

namespace magicstar::packet_adapters {
namespace detail {

inline constexpr auto* kP630InventoryShield = FindP630ItemIdentity("minecraft:shield");
static_assert(kP630InventoryShield && kP630InventoryShield->item_id == 358);

template <P630TerrainNetworkIds Mode>
struct P630InventoryDisplayProfile {
    using Binding = P630CatalogueBinding;
    static constexpr auto ShieldId = kP630InventoryShield->item_id;

    [[nodiscard]] static std::optional<std::uint32_t> ProjectBlock(std::uint32_t sourceId) {
        const auto target = ProjectP2225TerrainToP630(sourceId, Mode);
        // Unlike #21, a block with ordinal zero must not be serialized
        // as the same footer value as a native stack without any block.
        if (!target || *target == 0) return std::nullopt;
        return target;
    }
};

template <class Convert>
[[nodiscard]] inline P2225InventoryConversionStatus WithP630InventoryMode(
    P630TerrainNetworkIds mode, const Convert& convert) {
    switch (mode) {
    case P630TerrainNetworkIds::StateHashes:
        return convert.template operator()<P630InventoryDisplayProfile<P630TerrainNetworkIds::StateHashes>>();
    case P630TerrainNetworkIds::PaletteOrdinals:
        return convert.template operator()<P630InventoryDisplayProfile<P630TerrainNetworkIds::PaletteOrdinals>>();
    }
    return P2225InventoryConversionStatus::Unsupported;
}

} // namespace detail

// Outbound-only, bound to the actual mode of the same authenticated
// generation's #11 and accompanying #162. Neither mode falls back.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225InventoryContentToP630(
    std::string_view body, std::string& output, const P630CatalogueBinding* binding,
    P630TerrainNetworkIds publishedMode) {
    return detail::WithP630InventoryMode(publishedMode, [&]<class Profile>() {
        return detail::ConvertP120OrdinaryInventoryContent<Profile>(body, output, binding);
    });
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225InventorySlotToP630(
    std::string_view body, std::string& output, const P630CatalogueBinding* binding,
    P630TerrainNetworkIds publishedMode) {
    return detail::WithP630InventoryMode(publishedMode, [&]<class Profile>() {
        return detail::ConvertP120OrdinaryInventorySlot<Profile>(body, output, binding);
    });
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225EquipmentToP630(
    std::uint32_t packetId, std::string_view body, std::string& output,
    const P630CatalogueBinding* binding, std::uint64_t announcedRuntimeId,
    P630TerrainNetworkIds publishedMode) {
    return detail::WithP630InventoryMode(publishedMode, [&]<class Profile>() {
        return detail::ConvertP120OrdinaryEquipment<Profile>(
            packetId, body, output, binding, announcedRuntimeId);
    });
}

} // namespace magicstar::packet_adapters
