#pragma once

#include "MagicStar/PacketAdapters/P120/P120FlatCreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P630ItemIdentity.h"
#include "MagicStar/PacketAdapters/P120/P630Terrain.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP630CreativeContentPacketId = 145;

namespace detail {

struct P630CreativeProfile {
    static constexpr std::size_t EmbeddedSize = kP630BdsReferenceBodySize;
    [[nodiscard]] static std::string EmbeddedItems() { return BuildP630BdsReferenceEmbeddedItemRegistry(); }
    [[nodiscard]] static std::optional<FlatLegacyCatalogueItem> Find(std::string_view name) {
        const auto* item = FindP630ItemIdentity(name);
        return item ? std::optional{FlatLegacyCatalogueItem{item->item_id, item->component_based}} : std::nullopt;
    }
};

} // namespace detail

using P630CatalogueBinding = detail::FlatLegacyCatalogueBinding<detail::P630CreativeProfile>;
using P630CatalogueSha256 = detail::FlatLegacyCatalogueSha256;
using P630CreativeContentDiagnostics = detail::FlatLegacyCreativeDiagnostics;

// The actual native #162 and the exact companion 630 #11 item field. The
// caller must use the same generation and send its 630 #162 first.
[[nodiscard]] inline const P630CatalogueBinding* BindP630VanillaCatalogue(
    std::string_view nativeRegistry, std::string_view embeddedItems, P630CatalogueSha256 sha256) {
    return P630CatalogueBinding::Bind(nativeRegistry, embeddedItems, sha256);
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CreativeContentToP630(
    std::string_view body, std::string& output, const P630CatalogueBinding* binding,
    P630TerrainNetworkIds publishedMode, P630CreativeContentDiagnostics* diagnostics = nullptr) {
    if (publishedMode != P630TerrainNetworkIds::StateHashes && publishedMode != P630TerrainNetworkIds::PaletteOrdinals)
        return P2225InventoryConversionStatus::Unsupported;
    const auto project = [publishedMode](std::uint32_t source) -> std::optional<std::uint32_t> {
        if (source == 0) return 0U; // No associated block in an Item stack.
        const auto target = ProjectP2225TerrainToP630(source, publishedMode);
        // The same 0 is a legitimate ordinal for #21, but the standalone
        // Item footer cannot prove that it represents a block here.
        if (!target || *target == 0) return std::nullopt;
        return target;
    };
    return detail::ConvertFlatLegacyCreativeContent(body, output, binding, project, diagnostics);
}

} // namespace magicstar::packet_adapters
