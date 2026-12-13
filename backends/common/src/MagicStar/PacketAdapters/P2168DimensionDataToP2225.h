#pragma once

#include "MagicStar/PacketAdapters/PacketWire.h"
#include "MagicStar/PacketAdapters/P2225DimensionDataReader.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

enum class P2168ToP2225DimensionDataStatus { Converted, Malformed, Unsupported, TooLarge };

[[nodiscard]] inline P2168ToP2225DimensionDataStatus ConvertP2168DimensionDataToP2225(
    std::string_view body, std::string& output) {
    using Status = P2168ToP2225DimensionDataStatus;
    constexpr auto body_budget = detail::kP2225DimensionDataBodyBudget;
    constexpr std::size_t minimum_definition_size = 21; // Name length, four VarInts, and UUID.
    constexpr std::string_view presentation_defaults{"\0\0\0", 3};
    if (body.size() > body_budget) return Status::TooLarge;

    detail::PacketCursor cursor(body);
    const auto count = cursor.var32();
    if (count > 256 || cursor.count(count, minimum_definition_size) != count || !cursor.valid()) {
        return Status::Malformed;
    }
    std::string converted(body.substr(0, cursor.offset()));
    converted.reserve(body.size());
    bool unsupported = false;
    for (std::uint32_t index = 0; index < count; ++index) {
        const auto name = cursor.offset();
        cursor.string();
        const auto name_end = cursor.offset();
        const auto maximum_y_exclusive = cursor.signed32();
        const auto minimum = cursor.offset();
        const auto minimum_y = cursor.signed32();
        const auto generator = cursor.offset();
        cursor.vars(2); // Generator and dimension type.
        cursor.skip(16); // Pack UUID.
        if (!cursor.valid()) return Status::Malformed;

        const auto height = static_cast<std::int64_t>(maximum_y_exclusive) - minimum_y;
        if (height <= 0 || height > std::numeric_limits<std::int32_t>::max()) {
            unsupported = true;
            continue;
        }
        converted.append(body.substr(name, name_end - name));
        converted.append(body.substr(minimum, generator - minimum));
        wire::appendVarUInt32(converted, static_cast<std::uint32_t>(height) << 1);
        converted.append(body.substr(generator, cursor.offset() - generator));
        // 2168 carried no biome or cloud settings for a dimension definition.
        converted.append(presentation_defaults);
    }
    if (!cursor.finished()) return Status::Malformed;
    if (unsupported) return Status::Unsupported;
    if (converted.size() > body_budget) return Status::TooLarge;
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
