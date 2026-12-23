#pragma once

#include "MagicStar/PacketAdapters/P120/P120FlatCreativeContent.h"
#include "MagicStar/PacketAdapters/P120/P618BootstrapData.h"
#include "MagicStar/PacketAdapters/P120/P618Terrain.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP618CreativeContentPacketId = 145;

namespace detail {

struct P618CreativeProfile {
    static constexpr std::size_t EmbeddedSize = kP618ItemFieldBodySize;
    [[nodiscard]] static std::string EmbeddedItems() { return BuildP618BdsReferenceEmbeddedItemRegistry(); }
    [[nodiscard]] static std::optional<FlatLegacyCatalogueItem> Find(std::string_view name) {
        const auto* item = FindP618ItemIdentity(name);
        return item ? std::optional{FlatLegacyCatalogueItem{item->item_id, item->component_based}} : std::nullopt;
    }
};

} // namespace detail

using P618CatalogueBinding = detail::FlatLegacyCatalogueBinding<detail::P618CreativeProfile>;
using P618CatalogueSha256 = detail::FlatLegacyCatalogueSha256;
using P618CreativeContentDiagnostics = detail::FlatLegacyCreativeDiagnostics;

// The actual native #162 and the exact companion 618 #11 item field. The
// caller must use the same generation and send its 618 #162 first.
[[nodiscard]] inline const P618CatalogueBinding* BindP618VanillaCatalogue(
    std::string_view nativeRegistry, std::string_view embeddedItems, P618CatalogueSha256 sha256) {
    return P618CatalogueBinding::Bind(nativeRegistry, embeddedItems, sha256);
}

[[nodiscard]] inline P2225InventoryConversionStatus ConvertP2225CreativeContentToP618(
    std::string_view body, std::string& output, const P618CatalogueBinding* binding,
    P618TerrainNetworkIds publishedMode, P618CreativeContentDiagnostics* diagnostics = nullptr) {
    if (publishedMode != P618TerrainNetworkIds::StateHashes && publishedMode != P618TerrainNetworkIds::PaletteOrdinals)
        return P2225InventoryConversionStatus::Unsupported;
    const auto project = [publishedMode](std::uint32_t source) -> std::optional<std::uint32_t> {
        if (source == 0) return 0U; // No associated block in an Item stack.
        const auto target = ProjectP2225TerrainToP618(source, publishedMode);
        // The same 0 is a legitimate ordinal for #21, but the standalone
        // Item footer cannot prove that it represents a block here.
        if (!target || *target == 0) return std::nullopt;
        return target;
    };
    return detail::ConvertFlatLegacyCreativeContent(body, output, binding, project, diagnostics);
}

} // namespace magicstar::packet_adapters
