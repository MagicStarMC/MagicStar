#pragma once

#include "MagicStar/PacketAdapters/P2225DimensionDataReader.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

enum class P2193ToP2225DimensionDataStatus { Converted, Malformed, TooLarge };

// The source omits the cloud fields, which decode as height 0 and rendering disabled in 2193.
[[nodiscard]] inline P2193ToP2225DimensionDataStatus ConvertP2193DimensionDataToP2225(
    std::string_view body, std::string& output) {
    using Status = P2193ToP2225DimensionDataStatus;
    constexpr auto bodyBudget = detail::kP2225DimensionDataBodyBudget;
    // The 2193 packet schema limits the dimension name and default biome identifiers.
    constexpr std::size_t identifierLimit = 256;
    constexpr std::string_view defaultCloudFields{"\0\0", 2};
    if (body.size() > bodyBudget) return Status::TooLarge;

    detail::PacketCursor cursor(body);
    const auto count = cursor.count(cursor.var32(), detail::kP2193DimensionDefinitionMinBytes);
    if (!cursor.valid()) return Status::Malformed;
    if (count > (bodyBudget - body.size()) / defaultCloudFields.size()) return Status::TooLarge;

    std::string converted(body.substr(0, cursor.offset()));
    converted.reserve(body.size() + count * defaultCloudFields.size());
    for (std::uint32_t index = 0; index < count; ++index) {
        const auto definition = detail::ReadDimensionDefinitionPrefix(cursor, body);
        if (!definition || definition->dimension_name.size() > identifierLimit ||
            definition->default_biome.size() > identifierLimit) {
            return Status::Malformed;
        }
        converted.append(definition->without_clouds);
        converted.append(defaultCloudFields);
    }
    if (!cursor.finished()) return Status::Malformed;
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
