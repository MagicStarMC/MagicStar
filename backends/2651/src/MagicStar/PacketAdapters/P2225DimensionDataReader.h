#pragma once

#include "MagicStar/Common/PacketCursor.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace magicstar::packet_adapters::detail {

inline constexpr std::size_t kP2225DimensionDataBodyBudget = 1024U * 1024U;
// Two string lengths, four VarInts and the UUID.
inline constexpr std::size_t kP2193DimensionDefinitionMinBytes = 22;
inline constexpr std::size_t kP2225DimensionDefinitionMinBytes = kP2193DimensionDefinitionMinBytes + 2;

struct DimensionDefinitionPrefixView {
    std::string_view dimension_name;
    std::string_view name_field;
    std::int32_t minimum_y;
    std::int32_t height_range;
    std::string_view generator_dimension_and_pack;
    std::string_view default_biome;
    std::string_view without_clouds;
};

struct P2225DimensionDefinitionView : DimensionDefinitionPrefixView {
    std::int32_t cloud_height;
    bool render_clouds;
};

// The targets retain different parts of this definition byte-for-byte.
[[nodiscard]] inline std::optional<DimensionDefinitionPrefixView> ReadDimensionDefinitionPrefix(
    PacketCursor& cursor, std::string_view body) {
    const auto start = cursor.offset();
    const auto dimension_name = cursor.readString();
    const auto name_end = cursor.offset();
    const auto minimum_y = cursor.signed32();
    const auto height_range = cursor.signed32();
    const auto generator_start = cursor.offset();
    cursor.vars(2); // Generator and dimension type.
    cursor.skip(16); // Pack UUID.
    const auto pack_end = cursor.offset();
    const auto default_biome = cursor.readString();
    if (!cursor.valid()) return std::nullopt;

    return DimensionDefinitionPrefixView{
        dimension_name, body.substr(start, name_end - start), minimum_y, height_range,
        body.substr(generator_start, pack_end - generator_start), default_biome,
        body.substr(start, cursor.offset() - start)};
}

[[nodiscard]] inline std::optional<P2225DimensionDefinitionView> ReadP2225DimensionDefinition(
    PacketCursor& cursor, std::string_view body) {
    const auto prefix = ReadDimensionDefinitionPrefix(cursor, body);
    if (!prefix) return std::nullopt;
    const auto cloud_height = cursor.signed32();
    const auto render_clouds = cursor.boolean();
    if (!cursor.valid()) return std::nullopt;

    return P2225DimensionDefinitionView{*prefix, cloud_height, render_clouds};
}

} // namespace magicstar::packet_adapters::detail
