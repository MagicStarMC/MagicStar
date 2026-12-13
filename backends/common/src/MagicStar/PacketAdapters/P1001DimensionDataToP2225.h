#pragma once

#include "MagicStar/PacketAdapters/P2225DimensionDataReader.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

enum class P1001ToP2225DimensionDataStatus { Converted, Malformed, Unsupported, TooLarge };

[[nodiscard]] inline P1001ToP2225DimensionDataStatus ConvertP1001DimensionDataToP2225(
    std::string_view body, std::string& output) {
    using Status = P1001ToP2225DimensionDataStatus;
    constexpr auto budget = detail::kP2225DimensionDataBodyBudget;
    constexpr std::size_t minimumDefinitionSize = 5;
    constexpr std::size_t targetDefaultBytes = 19; // Nil pack UUID, empty biome and default cloud fields.
    if (body.size() > budget) return Status::TooLarge;

    detail::PacketCursor cursor(body);
    const auto count = cursor.var32();
    if (count > 256 || cursor.count(count, minimumDefinitionSize) != count || !cursor.valid())
        return Status::Malformed;

    std::string converted(body.substr(0, cursor.offset()));
    converted.reserve(body.size());
    bool unsupported = false;
    for (std::uint32_t index = 0; index < count; ++index) {
        const auto nameStart = cursor.offset();
        cursor.string();
        const auto nameEnd = cursor.offset();
        // Protocol 1001 inherits the maximum-first definition wire order.
        const auto maximumY = cursor.signed32();
        const auto minimumStart = cursor.offset();
        const auto minimumY = cursor.signed32();
        const auto generatorStart = cursor.offset();
        cursor.vars(2); // Generator and dimension type.
        if (!cursor.valid()) return Status::Malformed;

        const auto height = static_cast<std::int64_t>(maximumY) - minimumY;
        if (height <= 0 || height > std::numeric_limits<std::int32_t>::max()) {
            unsupported = true;
            continue;
        }

        converted.append(body.substr(nameStart, nameEnd - nameStart));
        converted.append(body.substr(minimumStart, generatorStart - minimumStart));
        binary::appendVarUInt(converted, static_cast<std::uint32_t>(height) << 1);
        converted.append(body.substr(generatorStart, cursor.offset() - generatorStart));
        converted.append(targetDefaultBytes, '\0');
    }
    if (!cursor.finished()) return Status::Malformed;
    if (unsupported) return Status::Unsupported;
    if (converted.size() > budget) return Status::TooLarge;
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
