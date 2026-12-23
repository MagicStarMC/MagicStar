#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

namespace magicstar::packet_adapters {

struct P120ReviewedAirContext {
    std::int32_t dimension{-1};
    std::uint32_t storageLayerIndex{0xffffffffU};
    std::uint32_t validatedStorageLayerCount{};
    // True only after the whole associated source payload proved there are
    // no block-entity records. An unparsed or deliberately omitted tail is false.
    bool verifiedNoBlockEntities{};
};

// Encodings of the stock, propertyless minecraft:air block state, and only
// in the mode each family currently advertises. This is not the item ID.
[[nodiscard]] constexpr std::optional<std::uint32_t> GetP120ReviewedAirNetworkId(
    std::uint32_t targetProtocol, bool targetStateHashes) {
    constexpr std::uint32_t airStateHash = 0xdbf44120U;
    switch (targetProtocol) {
    case 589: if (!targetStateHashes) return 11076U; break;
    case 594: if (!targetStateHashes) return 11064U; break;
    case 649: if (!targetStateHashes) return 11889U; break;
    case 618: case 622: case 630: case 662: case 671:
        if (targetStateHashes) return airStateHash;
        break;
    default: break;
    }
    return std::nullopt;
}

namespace detail {
// BDS 26.60.6 typed leaf_litter, Int growth 0..3 and four string directions.
// The other 16 registered rows, with growth 4..7, are deliberately excluded.
inline constexpr std::array<std::uint32_t, 16> kP2225ReviewedAirLeafLitterHashes{{
    0x00a55ba9U, 0x05645e28U, 0x200a28f1U, 0x576af652U,
    0x58b1545aU, 0x5bdd1223U, 0x6d49e4feU, 0x834b5ffcU,
    0xa1495c55U, 0xaa10c7fbU, 0xabb9eec3U, 0xc19c81d7U,
    0xd98bf63cU, 0xdc273719U, 0xeb4347dcU, 0xfba6861aU,
}};
} // namespace detail

[[nodiscard]] constexpr bool IsP2225ReviewedLeafLitterForP120Air(std::uint32_t sourceHash) {
    const auto& hashes = detail::kP2225ReviewedAirLeafLitterHashes;
    return std::binary_search(hashes.begin(), hashes.end(), sourceHash);
}

// Client-side terrain display only, after the exact mapper refused the ID.
// Uses only the eight exact protocol/mode pairs in GetP120ReviewedAirNetworkId.
// This does not enable a runtime path; the caller must verify a
// genuine native overworld payload, its fully parsed dry primary storage,
// and the absence of block entities. Never use this on a standalone #21,
// for item identity, or to interpret a client action. The caller must opt in,
// keep the source authoritative and guard interactions on masked positions.
[[nodiscard]] constexpr std::optional<std::uint32_t> ProjectP2225ReviewedP120Air(
    std::uint32_t sourceHash, std::uint32_t targetProtocol, bool targetStateHashes,
    P120ReviewedAirContext context) {
    if (context.dimension != 0 ||
        context.storageLayerIndex != 0 || context.validatedStorageLayerCount != 1 ||
        !context.verifiedNoBlockEntities || !IsP2225ReviewedLeafLitterForP120Air(sourceHash))
        return std::nullopt;
    return GetP120ReviewedAirNetworkId(targetProtocol, targetStateHashes);
}

} // namespace magicstar::packet_adapters
