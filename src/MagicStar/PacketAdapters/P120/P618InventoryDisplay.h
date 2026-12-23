#pragma once

#include "MagicStar/PacketAdapters/P120/P120OrdinaryInventoryDisplay.h"
#include "MagicStar/PacketAdapters/P120/P618CreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P618Terrain.h"

namespace magicstar::packet_adapters {
namespace detail {

inline constexpr auto* kP618InventoryShield = FindP618ItemIdentity("minecraft:shield");
static_assert(kP618InventoryShield && kP618InventoryShield->item_id == 357);

template <P618TerrainNetworkIds Mode>
struct P618InventoryDisplayProfile {
    using Binding = P618CatalogueBinding;
    static constexpr auto ShieldId = kP618InventoryShield->item_id;

    [[nodiscard]] static std::optional<std::uint32_t> ProjectBlock(std::uint32_t sourceId) {
        const auto target = ProjectP2225TerrainToP618(sourceId, Mode);
        // A real block with ordinal zero cannot share the item footer's
        // absent-block value; terrain #21 is a separate contract.
        if (!target || *target == 0) return std::nullopt;
        return target;
    }
};

template <class Convert>
[[nodiscard]] inline P2225InventoryConversionStatus WithP618InventoryMode(
    P618TerrainNetworkIds mode, const Convert& convert) {
    switch (mode) {
    case P618TerrainNetworkIds::StateHashes:
        return convert.template operator()<P618InventoryDisplayProfile<P618TerrainNetworkIds::StateHashes>>();
    case P618TerrainNetworkIds::PaletteOrdinals:
        return convert.template operator()<P618InventoryDisplayProfile<P618TerrainNetworkIds::PaletteOrdinals>>();
    }
    return P2225InventoryConversionStatus::Unsupported;
}

} // namespace detail

// Outbound only with the 1.20.30.02 item binding and mode already
// published by this exact authenticated connection's #11 and paired #162.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225InventoryContentToP618(
    std::string_view body, std::string& output, const P618CatalogueBinding* binding,
    P618TerrainNetworkIds publishedMode) {
    return detail::WithP618InventoryMode(publishedMode, [&]<class Profile>() {
        return detail::ConvertP120OrdinaryInventoryContent<Profile>(body, output, binding);
    });
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225InventorySlotToP618(
    std::string_view body, std::string& output, const P618CatalogueBinding* binding,
    P618TerrainNetworkIds publishedMode) {
    return detail::WithP618InventoryMode(publishedMode, [&]<class Profile>() {
        return detail::ConvertP120OrdinaryInventorySlot<Profile>(body, output, binding);
    });
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225EquipmentToP618(
    std::uint32_t packetId, std::string_view body, std::string& output,
    const P618CatalogueBinding* binding, std::uint64_t announcedRuntimeId,
    P618TerrainNetworkIds publishedMode) {
    return detail::WithP618InventoryMode(publishedMode, [&]<class Profile>() {
        return detail::ConvertP120OrdinaryEquipment<Profile>(
            packetId, body, output, binding, announcedRuntimeId);
    });
}

} // namespace magicstar::packet_adapters
