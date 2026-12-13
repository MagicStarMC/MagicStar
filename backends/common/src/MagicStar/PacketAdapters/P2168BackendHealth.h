#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2168BackendBootstrapBodies.h"

namespace magicstar::packet_adapters {
namespace detail {

inline constexpr std::size_t kP2168HealthBodyBudget = 64 * 1024;

inline void ReadP2168UpdateAttributes(PacketCursor& cursor) {
    // Both protocols encode the actor runtime ID as an unsigned VarInt64.
    cursor.var64();
    constexpr std::size_t minimumAttributeBytes = 6 * sizeof(float) + 2;
    constexpr std::size_t minimumModifierBytes = sizeof(float) + 2 * sizeof(std::int32_t) + 3;
    const auto attributeCount = cursor.count(cursor.var32(), minimumAttributeBytes);
    for (std::uint32_t index = 0; index < attributeCount && cursor.valid(); ++index) {
        for (unsigned field = 0; field < 6; ++field) cursor.finiteFloat();
        cursor.string();
        const auto modifierCount = cursor.count(cursor.var32(), minimumModifierBytes);
        for (std::uint32_t modifierIndex = 0; modifierIndex < modifierCount && cursor.valid(); ++modifierIndex) {
            cursor.string(); // Modifier ID.
            cursor.string(); // Modifier name.
            cursor.finiteFloat();
            const auto operation = cursor.little32();
            const auto operand = cursor.little32();
            cursor.boolean();
            if (operation > 3 || operand > 2) cursor.invalidate();
        }
    }
    cursor.var64(); // Server tick.
}

} // namespace detail

[[nodiscard]] inline P2168BootstrapBodyStatus ValidateP2168HealthBodyForP2225(
    std::uint32_t packetId, std::string_view body) {
    using Status = P2168BootstrapBodyStatus;
    if (packetId != 29 && packetId != 42) return Status::Unsupported;
    if (body.size() > detail::kP2168HealthBodyBudget) return Status::TooLarge;

    detail::PacketCursor cursor(body);
    if (packetId == 29) { // UpdateAttributes.
        detail::ReadP2168UpdateAttributes(cursor);
    } else { // SetHealth.
        cursor.signed32();
    }
    return cursor.finished() ? Status::Valid : Status::Malformed;
}

} // namespace magicstar::packet_adapters
