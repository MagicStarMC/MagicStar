#pragma once

#include "MagicStar/PacketAdapters/P120/P120FlatCreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P622ItemIdentity.h"
#include "MagicStar/PacketAdapters/P120/P622Terrain.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP622CreativeContentPacketId = 145;

namespace detail {

struct P622CreativeProfile {
    static constexpr std::size_t EmbeddedSize = kP622BdsReferenceBodySize;
    [[nodiscard]] static std::string EmbeddedItems() { return BuildP622BdsReferenceEmbeddedItemRegistry(); }
    [[nodiscard]] static std::optional<FlatLegacyCatalogueItem> Find(std::string_view name) {
        const auto* item = FindP622ItemIdentity(name);
        return item ? std::optional{FlatLegacyCatalogueItem{item->item_id, item->component_based}} : std::nullopt;
    }
};

} // namespace detail

using P622CatalogueBinding = detail::FlatLegacyCatalogueBinding<detail::P622CreativeProfile>;
using P622CatalogueSha256 = detail::FlatLegacyCatalogueSha256;
using P622CreativeContentDiagnostics = detail::FlatLegacyCreativeDiagnostics;

// The actual native #162 and the exact companion 622 #11 item field. The
// caller must use the same generation and send its 622 #162 first.
[[nodiscard]] inline const P622CatalogueBinding* BindP622VanillaCatalogue(
    std::string_view nativeRegistry, std::string_view embeddedItems, P622CatalogueSha256 sha256) {
    return P622CatalogueBinding::Bind(nativeRegistry, embeddedItems, sha256);
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CreativeContentToP622(
    std::string_view body, std::string& output, const P622CatalogueBinding* binding,
    P622TerrainNetworkIds publishedMode, P622CreativeContentDiagnostics* diagnostics = nullptr) {
    if (publishedMode != P622TerrainNetworkIds::StateHashes && publishedMode != P622TerrainNetworkIds::PaletteOrdinals)
        return P2225InventoryConversionStatus::Unsupported;
    const auto project = [publishedMode](std::uint32_t source) -> std::optional<std::uint32_t> {
        if (source == 0) return 0U; // No associated block in an Item stack.
        const auto target = ProjectP2225TerrainToP622(source, publishedMode);
        // The same 0 is a legitimate ordinal for #21, but the standalone
        // Item footer cannot prove that it represents a block here.
        if (!target || *target == 0) return std::nullopt;
        return target;
    };
    return detail::ConvertFlatLegacyCreativeContent(body, output, binding, project, diagnostics);
}

} // namespace magicstar::packet_adapters
