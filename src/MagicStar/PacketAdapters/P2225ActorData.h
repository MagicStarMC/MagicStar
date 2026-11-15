#pragma once

#include "MagicStar/PacketAdapters/P1001StartGameAdapter.h"
#include "MagicStar/PacketAdapters/P2225BlockProjection.h"
#include "MagicStar/PacketAdapters/PacketWire.h"

namespace magicstar::packet_adapters {

enum class P2225ActorDataConversionStatus { Converted, Malformed, Unsupported, TooLarge };
inline constexpr std::size_t kP2225ActorDataBodyBudget = 8U * 1024U * 1024U;

// Bodies only. Both pinned schemas use the same metadata keys and entity-property lists.
[[nodiscard]] inline P2225ActorDataConversionStatus convertP2225ActorDataToP1001(
    std::string_view body, std::string& output
) {
    using Status = P2225ActorDataConversionStatus;
    if (body.size() > kP2225ActorDataBodyBudget) { return Status::TooLarge; }
    detail::StartGameCursor cursor(body);
    std::string converted;
    std::size_t copied = 0;
    bool unavailable = false;
    auto copyThrough = [&](std::size_t end) {
        auto length = end - copied;
        if (length > kP2225ActorDataBodyBudget - converted.size()) { return false; }
        converted.append(body.substr(copied, length));
        copied = end;
        return true;
    };
    cursor.var64(); // ActorRuntimeID is an unsigned varint in both schemas.
    auto count = cursor.count(cursor.var32(), 4);
    for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
        auto key = cursor.var32();
        auto type = cursor.var32();
        auto legacyOffset = cursor.offset();
        auto legacyType = cursor.byte();
        if (!cursor.valid() || type != legacyType) { return Status::Malformed; }
        if (type > 8) { return Status::Unsupported; }
        // The common pinned key table ends at NameplateRenderDistanceMax (143).
        if (key > 143) { unavailable = true; }
        if (!copyThrough(legacyOffset)) { return Status::TooLarge; }
        copied = cursor.offset();
        switch (type) {
        case 0: cursor.skip(1); break;
        case 1: cursor.skip(2); break;
        case 2: {
            auto value = cursor.signed32();
            if (!cursor.valid()) { return Status::Malformed; }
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
                if (encoded.size() > kP2225ActorDataBodyBudget - converted.size()) { return Status::TooLarge; }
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
    auto integers = cursor.count(cursor.var32(), 2);
    for (std::uint32_t index = 0; index < integers && cursor.valid(); ++index) { cursor.vars(2); }
    auto floats = cursor.count(cursor.var32(), 5);
    for (std::uint32_t index = 0; index < floats && cursor.valid(); ++index) {
        (void)cursor.var32();
        cursor.finiteFloat();
    }
    cursor.var64(); // Tick
    if (!cursor.finished()) { return Status::Malformed; }
    if (unavailable) { return Status::Unsupported; }
    if (!copyThrough(body.size())) { return Status::TooLarge; }
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
