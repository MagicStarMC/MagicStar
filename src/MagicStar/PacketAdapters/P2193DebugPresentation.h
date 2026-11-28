#pragma once

#include "MagicStar/Common/PacketCursor.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool IsP2193DebugPresentationNotification(std::uint32_t id) {
    return id == 164 || id == 331; // ClientboundDebugRenderer and GraphicsParameterOverride
}

[[nodiscard]] inline bool ValidateP2193DebugPresentationNotification(std::uint32_t id, std::string_view body) {
    constexpr std::size_t kFloatBytes = 4;
    constexpr std::size_t kVec3Bytes = 3 * kFloatBytes;
    detail::PacketCursor cursor(body);
    switch (id) {
    case 164: {
        // The action uses the default cereal enum string encoding.
        const auto action = cursor.readString();
        const auto has_marker = cursor.boolean();
        if (action == "adddebugmarkercube" && has_marker) {
            if (cursor.readString().size() > 4096) return false;
            cursor.skip(kVec3Bytes + 4 + 8); // Position, packed ARGB and duration
        } else if (has_marker || (action != "cleardebugmarkers" && action != "invalid")) {
            return false;
        }
        return cursor.finished();
    }
    case 331: {
        const auto keyframes = cursor.var32();
        if (keyframes > 255) return false;
        cursor.skip(keyframes * (kFloatBytes + kVec3Bytes));
        if (cursor.boolean()) cursor.skip(kFloatBytes);
        if (cursor.boolean()) cursor.skip(kVec3Bytes);
        if (cursor.readString().size() > 255) return false;
        if (cursor.boolean() && cursor.readString().size() > 255) return false;
        constexpr std::uint8_t kOrbitalOffsetDegrees = 51;
        if (cursor.byte() > kOrbitalOffsetDegrees) return false;
        (void)cursor.boolean(); // Reset
        return cursor.finished();
    }
    default:
        return false;
    }
}

} // namespace magicstar::packet_adapters
