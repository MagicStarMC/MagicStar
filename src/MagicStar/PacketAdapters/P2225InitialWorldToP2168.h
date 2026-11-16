#pragma once

#include "MagicStar/PacketAdapters/P1001StartGameAdapter.h"
#include "MagicStar/PacketAdapters/PacketWire.h"
#include <limits>

namespace magicstar::packet_adapters {

enum class DimensionData2168Status { Converted, Malformed, Unsupported, TooLarge };

// Bodies only; the local budgets do not change the native dimension registry.
[[nodiscard]] inline DimensionData2168Status convertP2225DimensionDataToP2168(
    std::string_view body,
    std::string& output
) {
    using Status = DimensionData2168Status;
    constexpr std::size_t bodyBudget = 1024U * 1024U;
    if (body.size() > bodyBudget) { return Status::TooLarge; }

    detail::StartGameCursor cursor(body);
    auto count = cursor.var32();
    if (!cursor.valid() || count > 256 || cursor.count(count, 24) != count) {
        return Status::Malformed;
    }
    std::string converted(body.substr(0, cursor.offset()));
    bool unsupported = false;
    for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
        auto nameStart = cursor.offset();
        cursor.string();
        auto nameEnd = cursor.offset();
        auto minimumY = cursor.signed32();
        auto heightRange = cursor.signed32();
        auto sharedStart = cursor.offset();
        cursor.vars(2); // Generator and dimension type retain the native bytes and authority.
        cursor.skip(16); // Pack UUID.
        auto sharedEnd = cursor.offset();
        auto biomeLength = cursor.var32();
        cursor.skip(biomeLength);
        auto cloudHeight = cursor.signed32();
        auto renderClouds = cursor.boolean();
        if (!cursor.valid()) { return Status::Malformed; }

        auto exclusiveMaximum = static_cast<std::int64_t>(minimumY) + heightRange;
        // The target cannot express the new presentation fields or a nonpositive height.
        if (heightRange <= 0 || exclusiveMaximum > std::numeric_limits<std::int32_t>::max()
            || exclusiveMaximum < std::numeric_limits<std::int32_t>::min()
            || biomeLength != 0 || cloudHeight != 0 || renderClouds) {
            unsupported = true;
            continue;
        }
        converted.append(body.substr(nameStart, nameEnd - nameStart));
        auto appendSigned = [&converted](std::int32_t value) {
            auto bits = std::bit_cast<std::uint32_t>(value);
            wire::appendVarUInt32(converted, (bits << 1) ^ (0U - (bits >> 31)));
        };
        appendSigned(static_cast<std::int32_t>(exclusiveMaximum));
        appendSigned(minimumY);
        converted.append(body.substr(sharedStart, sharedEnd - sharedStart));
    }
    // Complete validation takes precedence over a valid but unrepresentable definition.
    if (!cursor.finished()) { return Status::Malformed; }
    if (unsupported) { return Status::Unsupported; }
    if (converted.size() > bodyBudget) { return Status::TooLarge; }
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
