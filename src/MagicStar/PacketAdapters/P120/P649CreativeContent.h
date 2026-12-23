#pragma once

#include "MagicStar/PacketAdapters/P120/P120FlatCreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P649ItemIdentity.h"
#include "MagicStar/PacketAdapters/P120/P649Terrain.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP649CreativeContentPacketId = 145;

namespace detail {

struct P649CreativeProfile {
    static constexpr std::size_t EmbeddedSize = kP649BdsReferenceBodySize;
    [[nodiscard]] static std::string EmbeddedItems() { return BuildP649BdsReferenceEmbeddedItemRegistry(); }
    [[nodiscard]] static std::optional<FlatLegacyCatalogueItem> Find(std::string_view name) {
        const auto& items = kP649BdsItemFacts;
        const auto row = std::lower_bound(items.begin(), items.end(), name,
            [](const auto& fact, auto key) { return fact.identity.name < key; });
        if (row == items.end() || row->identity.name != name || !row->agreed) return std::nullopt;
        return FlatLegacyCatalogueItem{row->identity.item_id, row->component_based};
    }
};

} // namespace detail

using P649CatalogueBinding = detail::FlatLegacyCatalogueBinding<detail::P649CreativeProfile>;
using P649CatalogueSha256 = detail::FlatLegacyCatalogueSha256;
using P649CreativeContentDiagnostics = detail::FlatLegacyCreativeDiagnostics;

// The actual native #162 and exact 649 StartGame item field. The caller
// publishes the same generation's matching legacy #162 before #145.
[[nodiscard]] inline const P649CatalogueBinding* BindP649VanillaCatalogue(
    std::string_view nativeRegistry, std::string_view embeddedItems, P649CatalogueSha256 sha256) {
    return P649CatalogueBinding::Bind(nativeRegistry, embeddedItems, sha256);
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CreativeContentToP649(
    std::string_view body, std::string& output, const P649CatalogueBinding* binding,
    P649TerrainNetworkIds publishedMode, P649CreativeContentDiagnostics* diagnostics = nullptr) {
    if (publishedMode != P649TerrainNetworkIds::PaletteOrdinals)
        return P2225InventoryConversionStatus::Unsupported;
    const auto project = [publishedMode](std::uint32_t source) -> std::optional<std::uint32_t> {
        if (source == 0) return 0U; // No block attached to the item.
        const auto target = ProjectP2225TerrainToP649(source, publishedMode);
        // Not the #21 contract: item stacks cannot safely distinguish the
        // first actual block ordinal from the no-block footer sentinel.
        if (!target || *target == 0) return std::nullopt;
        return target;
    };
    return detail::ConvertFlatLegacyCreativeContent(body, output, binding, project, diagnostics);
}

} // namespace magicstar::packet_adapters
