#pragma once

#include "MagicStar/PacketAdapters/P120/P120OrdinaryInventoryDisplay.h"
#include "MagicStar/PacketAdapters/P120/P622CreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P622Terrain.h"

namespace magicstar::packet_adapters {
namespace detail {

inline constexpr auto* kP622InventoryShield = FindP622ItemIdentity("minecraft:shield");
static_assert(kP622InventoryShield && kP622InventoryShield->item_id == 357);

template <P622TerrainNetworkIds Mode>
struct P622InventoryDisplayProfile {
    using Binding = P622CatalogueBinding;
    static constexpr auto ShieldId = kP622InventoryShield->item_id;

    [[nodiscard]] static std::optional<std::uint32_t> ProjectBlock(std::uint32_t sourceId) {
        const auto target = ProjectP2225TerrainToP622(sourceId, Mode);
        // A real block with ordinal zero cannot share the item footer's
        // absent-block value; terrain #21 is a separate contract.
        if (!target || *target == 0) return std::nullopt;
        return target;
    }
};

template <class Convert>
[[nodiscard]] inline P2225InventoryConversionStatus WithP622InventoryMode(
    P622TerrainNetworkIds mode, const Convert& convert) {
    switch (mode) {
    case P622TerrainNetworkIds::StateHashes:
        return convert.template operator()<P622InventoryDisplayProfile<P622TerrainNetworkIds::StateHashes>>();
    case P622TerrainNetworkIds::PaletteOrdinals:
        return convert.template operator()<P622InventoryDisplayProfile<P622TerrainNetworkIds::PaletteOrdinals>>();
    }
    return P2225InventoryConversionStatus::Unsupported;
}

} // namespace detail

// Outbound only with the 1.20.40.01 item binding and mode already
// published by this exact authenticated connection's #11 and paired #162.
[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225InventoryContentToP622(
    std::string_view body, std::string& output, const P622CatalogueBinding* binding,
    P622TerrainNetworkIds publishedMode) {
    return detail::WithP622InventoryMode(publishedMode, [&]<class Profile>() {
        return detail::ConvertP120OrdinaryInventoryContent<Profile>(body, output, binding);
    });
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225InventorySlotToP622(
    std::string_view body, std::string& output, const P622CatalogueBinding* binding,
    P622TerrainNetworkIds publishedMode) {
    return detail::WithP622InventoryMode(publishedMode, [&]<class Profile>() {
        return detail::ConvertP120OrdinaryInventorySlot<Profile>(body, output, binding);
    });
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225EquipmentToP622(
    std::uint32_t packetId, std::string_view body, std::string& output,
    const P622CatalogueBinding* binding, std::uint64_t announcedRuntimeId,
    P622TerrainNetworkIds publishedMode) {
    return detail::WithP622InventoryMode(publishedMode, [&]<class Profile>() {
        return detail::ConvertP120OrdinaryEquipment<Profile>(
            packetId, body, output, binding, announcedRuntimeId);
    });
}

} // namespace magicstar::packet_adapters
