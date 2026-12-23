#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225ActorDataCodec.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP671SelfMetadataPacketId = 39;

// The bounded self-player profile is independent of generic actor metadata.
// The caller must provide the runtime ID previously sent in this generation's
// StartGame. This is never a client-origin packet or an identity resolver.
[[nodiscard]] inline bool ProjectP2225SelfMetadataToP671(
    std::string_view body, std::uint64_t playerRuntimeId, std::string& target) {
    constexpr std::size_t kBodyBudget = 8192;
    constexpr std::size_t kNativeKeyBound = 144;
    if (!playerRuntimeId || body.size() > kBodyBudget) return false;
    detail::StartGameCursor cursor(body);
    if (cursor.var64() != playerRuntimeId) return false;
    const auto afterRuntime = cursor.offset();
    const auto count = cursor.count(cursor.var32(), 4);
    if (!cursor.valid() || count > kNativeKeyBound) return false;

    std::array<bool, kNativeKeyBound> seen{};
    std::string fields;
    fields.reserve(body.size());
    std::uint32_t kept = 0;
    for (std::uint32_t row = 0; row < count; ++row) {
        detail::P2225ActorMetadataEntry field;
        if (detail::ReadP2225ActorMetadataHeader(cursor, field) != P2225ActorDataConversionStatus::Converted ||
            field.key >= seen.size() || seen[field.key]) return false;
        seen[field.key] = true;
        detail::ReadP2225ActorMetadataValue(cursor, field);
        if (!cursor.valid()) return false;

        switch (field.key) {
        case 0: case 92: // FLAGS / FLAGS2, signed VarInt64 bitsets.
            if (field.type != 7) return false;
            if (field.key == 92) {
                // PMMP and Cloudburst v671 put BodyRotationBlocked at 118,
                // the last established 671 flag. Do not clear newer active
                // bits or infer that their effects are the same as old ones.
                auto at = field.value_offset;
                const auto encoded = wire::readVarUInt<std::uint64_t>(body, at);
                if (!encoded || at != field.end) return false;
                const auto bits = (*encoded >> 1) ^ (std::uint64_t{0} - (*encoded & 1U));
                if ((bits >> (119 - 64)) != 0) return false;
            }
            break;
        case 7: case 42: // current and maximum air supply, LE Int16.
            if (field.type != 1) return false;
            break;
        case 38: case 53: case 54: // scale and bounding box dimensions.
            if (field.type != 3) return false;
            break;
        default:
            continue; // Other keys are not part of the verified self profile.
        }

        // The old envelope contains the key, type and value but no second
        // selector. The matched value is otherwise byte-exact.
        fields.append(body.substr(field.begin, field.selector_offset - field.begin));
        fields.append(body.substr(field.value_offset, field.end - field.value_offset));
        ++kept;
    }

    const auto propertiesAt = cursor.offset();
    detail::ReadP2225ActorProperties(cursor);
    const auto tickAt = cursor.offset();
    cursor.var64();
    // Do not forward or silently clear unbound native property indices.
    if (!cursor.finished() || !kept || body.substr(propertiesAt, tickAt - propertiesAt) !=
        std::string_view("\0\0", 2)) return false;

    std::string converted(body.substr(0, afterRuntime));
    wire::appendVarUInt32(converted, kept);
    converted.append(fields);
    converted.append(body.substr(propertiesAt)); // two empty property lists and exact native tick
    target.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
