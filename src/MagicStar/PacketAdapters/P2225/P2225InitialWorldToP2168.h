#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P2225/P2225DimensionDataReader.h"

#include <bit>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

enum class DimensionData2168Status { Converted, Malformed, Unsupported, TooLarge };

// Bodies only; the local budgets do not change the native dimension registry.
[[nodiscard]] inline DimensionData2168Status convertP2225DimensionDataToP2168(
    std::string_view body,
    std::string& output
) {
    using Status = DimensionData2168Status;
    constexpr auto bodyBudget = detail::kP2225DimensionDataBodyBudget;
    if (body.size() > bodyBudget) { return Status::TooLarge; }

    detail::PacketCursor cursor(body);
    const auto count = cursor.var32();
    if (!cursor.valid() || count > 256 ||
        cursor.count(count, detail::kP2225DimensionDefinitionMinBytes) != count) {
        return Status::Malformed;
    }
    std::string converted(body.substr(0, cursor.offset()));
    bool unsupported = false;
    for (std::uint32_t index = 0; index < count; ++index) {
        const auto definition = detail::ReadP2225DimensionDefinition(cursor, body);
        if (!definition) { return Status::Malformed; }

        const auto minimumY = definition->minimum_y;
        const auto heightRange = definition->height_range;
        const auto exclusiveMaximum = static_cast<std::int64_t>(minimumY) + heightRange;
        // The target cannot express the new presentation fields or a nonpositive height.
        if (heightRange <= 0 || exclusiveMaximum > std::numeric_limits<std::int32_t>::max()
            || exclusiveMaximum < std::numeric_limits<std::int32_t>::min()
            || !definition->default_biome.empty() || definition->cloud_height != 0 || definition->render_clouds) {
            unsupported = true;
            continue;
        }
        converted.append(definition->name_field);
        auto appendSigned = [&converted](std::int32_t value) {
            auto bits = std::bit_cast<std::uint32_t>(value);
            wire::appendVarUInt32(converted, (bits << 1) ^ (0U - (bits >> 31)));
        };
        appendSigned(static_cast<std::int32_t>(exclusiveMaximum));
        appendSigned(minimumY);
        converted.append(definition->generator_dimension_and_pack);
    }
    // Complete validation takes precedence over a valid but unrepresentable definition.
    if (!cursor.finished()) { return Status::Malformed; }
    if (unsupported) { return Status::Unsupported; }
    if (converted.size() > bodyBudget) { return Status::TooLarge; }
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
