#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

#include "MagicStar/PacketAdapters/P120/P120UnsupportedTerrainAir.h"

namespace magicstar::packet_adapters {
namespace detail {

struct P120ReviewedDryAmethystRow {
    std::uint32_t nativeHash;
    std::uint32_t ordinal589;
    std::uint32_t ordinal594;
};

// Exactly the 20 typed states needed by the reviewed original. CC0 0211
// maps old facing_direction Int 0..5 to block_face String
// down/up/north/south/west/east. No growth, direction or shape is lost.
// 1.20.0.01/.11.01/.15.01 ordinals independently checked against stock
// BDS and Cloudburst. Both 594 builds agree. No assumed adjacent ordinals.
inline constexpr std::array<P120ReviewedDryAmethystRow, 20> kP120ReviewedDryAmethystRows{{
    {0x06e9ee90U, 1026U, 1029U}, // small south
    {0x13724449U, 12639U, 12638U}, // cluster down
    {0x1993b278U, 12644U, 12643U}, // cluster east
    {0x20fe8898U, 6678U, 6671U}, // medium up
    {0x225eff07U, 1028U, 1031U}, // small east
    {0x4a663a49U, 7465U, 7461U}, // large west
    {0x67aaece6U, 6682U, 6675U}, // medium east
    {0x887ecfdeU, 1025U, 1028U}, // small north
    {0x8a067db5U, 6679U, 6672U}, // medium north
    {0x99dbf662U, 12643U, 12642U}, // cluster west
    {0x9a08922dU, 1027U, 1030U}, // small west
    {0xb4c6b365U, 1024U, 1027U}, // small up
    {0xc6c33c82U, 12640U, 12639U}, // cluster up
    {0xcc72b811U, 12642U, 12641U}, // cluster south
    {0xd3ff78d2U, 7461U, 7457U}, // large down
    {0xda84f19bU, 7466U, 7462U}, // large east
    {0xdef173ffU, 6680U, 6673U}, // medium south
    {0xe7c410a9U, 7462U, 7458U}, // large up
    {0xf3b9f784U, 7464U, 7460U}, // large south
    {0xf8f7744cU, 6681U, 6674U}, // medium west
}};

static_assert(std::is_sorted(kP120ReviewedDryAmethystRows.begin(), kP120ReviewedDryAmethystRows.end(),
    [](const auto& a, const auto& b) { return a.nativeHash < b.nativeHash; }));

} // namespace detail

[[nodiscard]] constexpr bool HasP120ReviewedDryAmethyst(
    std::uint32_t targetProtocol, bool targetStateHashes) {
    return !targetStateHashes && (targetProtocol == 589U || targetProtocol == 594U);
}

// Only a complete, dry primary storage in an entity-free read-only #174
// reply. Keep all palette positions and packed indices, even unused slots.
// Not a wet mapping, no air fallback, inverse, #21 or inventory use.
[[nodiscard]] constexpr std::optional<std::uint32_t> ProjectP2225ReviewedP120DryAmethyst(
    std::uint32_t sourceHash, std::uint32_t targetProtocol, bool targetStateHashes,
    P120ReviewedAirContext context, bool dryAmethystOptIn = false) {
    if (!dryAmethystOptIn || !HasP120ReviewedDryAmethyst(targetProtocol, targetStateHashes) ||
        context.dimension != 0 || context.storageLayerIndex != 0 ||
        context.validatedStorageLayerCount != 1 || !context.verifiedNoBlockEntities)
        return std::nullopt;

    const auto& rows = detail::kP120ReviewedDryAmethystRows;
    const auto it = std::lower_bound(rows.begin(), rows.end(), sourceHash,
        [](const auto& row, auto hash) { return row.nativeHash < hash; });
    if (it == rows.end() || it->nativeHash != sourceHash) return std::nullopt;
    return targetProtocol == 589U ? it->ordinal589 : it->ordinal594;
}

} // namespace magicstar::packet_adapters
