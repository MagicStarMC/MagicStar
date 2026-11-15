#pragma once

#include "MagicStar/PacketAdapters/P1001StartGameAdapter.h"
#include "MagicStar/PacketAdapters/P2225BlockProjection.h"
#include "MagicStar/PacketAdapters/PacketWire.h"

#include <utility>

namespace magicstar::packet_adapters {

enum class P2225ActorDataConversionStatus { Converted, Malformed, Unsupported, TooLarge };
inline constexpr std::size_t kP2225ActorDataBodyBudget = 8U * 1024U * 1024U;

namespace detail {

struct P2225ActorPropertiesProjection {
    P2225ActorDataConversionStatus status;
    bool complete;
    std::string bytes;
};

// The envelope must finish validation before reporting a parsed but unavailable value.
[[nodiscard]] inline P2225ActorPropertiesProjection projectP2225ActorMetadataToP1001(
    std::string_view body, StartGameCursor& cursor
) {
    using Status = P2225ActorDataConversionStatus;
    std::string converted;
    std::size_t copied = cursor.offset();
    auto projectionBudget = kP2225ActorDataBodyBudget - copied;
    bool unavailable = false;
    auto copyThrough = [&](std::size_t end) {
        auto length = end - copied;
        if (length > projectionBudget - converted.size()) { return false; }
        converted.append(body.substr(copied, length));
        copied = end;
        return true;
    };
    auto count = cursor.count(cursor.var32(), 4);
    for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
        auto key = cursor.var32();
        auto type = cursor.var32();
        auto legacyOffset = cursor.offset();
        auto legacyType = cursor.byte();
        if (!cursor.valid() || type != legacyType) { return {Status::Malformed, false, {}}; }
        if (type > 8) { return {Status::Unsupported, false, {}}; }
        // The common pinned key table ends at NameplateRenderDistanceMax (143).
        if (key > 143) { unavailable = true; }
        if (!copyThrough(legacyOffset)) { return {Status::TooLarge, false, {}}; }
        copied = cursor.offset();
        switch (type) {
        case 0: cursor.skip(1); break;
        case 1: cursor.skip(2); break;
        case 2: {
            auto value = cursor.signed32();
            if (!cursor.valid()) { return {Status::Malformed, false, {}}; }
            // Key 16 is also HorseFlags/WitherSkullDangerous/DisplayFirework.
            // Nonzero values require actor-type ownership before block projection is safe.
            if (key == 16 && value != 0) { unavailable = true; }
            if (key == 23) {
                // These network IDs occupy the complete signed metadata integer bit pattern.
                auto target = projectP2225BlockNetworkIdToP1001(std::bit_cast<std::uint32_t>(value));
                if (!target) { unavailable = true; }
                auto bits = target.value_or(0);
                std::string encoded;
                wire::appendVarUInt32(encoded, (bits << 1) ^ (0U - (bits >> 31)));
                if (encoded.size() > projectionBudget - converted.size()) { return {Status::TooLarge, false, {}}; }
                converted.append(encoded);
                copied = cursor.offset();
            }
            break;
        }
        case 3: cursor.finiteFloat(); break;
        case 4: cursor.string(); break;
        case 5: cursor.compound(); break;
        case 6: cursor.vars(3); break;
        case 7: cursor.var64(); break;
        case 8:
            for (unsigned axis = 0; axis < 3; ++axis) { cursor.finiteFloat(); }
            break;
        }
    }
    if (!cursor.valid()) { return {Status::Malformed, false, {}}; }
    if (unavailable) { return {Status::Unsupported, true, {}}; }
    if (!copyThrough(cursor.offset())) { return {Status::TooLarge, true, {}}; }
    return {Status::Converted, true, std::move(converted)};
}

[[nodiscard]] inline P2225ActorPropertiesProjection projectP2225ActorPropertiesToP1001(
    std::string_view body, StartGameCursor& cursor
) {
    using Status = P2225ActorDataConversionStatus;
    auto start = cursor.offset();
    auto projection = projectP2225ActorMetadataToP1001(body, cursor);
    if (!projection.complete) { return projection; }
    auto propertiesOffset = cursor.offset();
    auto integers = cursor.count(cursor.var32(), 2);
    for (std::uint32_t index = 0; index < integers && cursor.valid(); ++index) { cursor.vars(2); }
    auto floats = cursor.count(cursor.var32(), 5);
    for (std::uint32_t index = 0; index < floats && cursor.valid(); ++index) {
        (void)cursor.var32();
        cursor.finiteFloat();
    }
    if (!cursor.valid()) { return {Status::Malformed, false, {}}; }
    if (projection.status != Status::Converted) { return projection; }
    auto propertiesBytes = cursor.offset() - propertiesOffset;
    if (propertiesBytes > kP2225ActorDataBodyBudget - start - projection.bytes.size()) {
        return {Status::TooLarge, true, {}};
    }
    projection.bytes.append(body.substr(propertiesOffset, propertiesBytes));
    return projection;
}

} // namespace detail

// Bodies only. Both pinned schemas use the same metadata keys and entity-property lists.
[[nodiscard]] inline P2225ActorDataConversionStatus convertP2225ActorDataToP1001(
    std::string_view body, std::string& output
) {
    using Status = P2225ActorDataConversionStatus;
    if (body.size() > kP2225ActorDataBodyBudget) { return Status::TooLarge; }
    detail::StartGameCursor cursor(body);
    cursor.var64(); // ActorRuntimeID
    auto propertiesOffset = cursor.offset();
    auto projection = detail::projectP2225ActorPropertiesToP1001(body, cursor);
    if (!projection.complete) { return projection.status; }
    auto tickOffset = cursor.offset();
    cursor.var64();
    if (!cursor.finished()) { return Status::Malformed; }
    if (projection.status != Status::Converted) { return projection.status; }
    auto envelopeSize = propertiesOffset + body.size() - tickOffset;
    if (projection.bytes.size() > kP2225ActorDataBodyBudget - envelopeSize) { return Status::TooLarge; }
    std::string converted(body.substr(0, propertiesOffset));
    converted.append(projection.bytes);
    converted.append(body.substr(tickOffset));
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
