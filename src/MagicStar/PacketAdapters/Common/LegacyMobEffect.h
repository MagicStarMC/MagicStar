#pragma once

#include "MagicStar/Common/PacketCursor.h"

namespace magicstar::packet_adapters {

// Breath of the Nautilus starts at 898. Freezing (38) starts at the native
// release, after the last legacy recipient (2193).
[[nodiscard]] constexpr bool IsLegacyMobEffect(int protocol, std::uint32_t effect) {
    return effect >= 1 && effect <= (protocol < 898 ? 36U : 37U);
}

struct LegacyMobEffect {
    std::size_t tickOffset;
    std::uint64_t tick;
    bool supported;
};

[[nodiscard]] inline LegacyMobEffect ReadLegacyMobEffect(detail::PacketCursor& cursor, int protocol) {
    cursor.var64(); // Actor runtime ID
    const auto operation = cursor.byte();
    const auto effect = cursor.signed32();
    cursor.signed32(); // Amplifier
    cursor.boolean();  // Particles
    cursor.signed32(); // Duration
    const auto offset = cursor.offset();
    const auto tick = cursor.var64();
    cursor.boolean(); // Ambient
    return {offset, tick, operation >= 1 && operation <= 3 &&
                          IsLegacyMobEffect(protocol, static_cast<std::uint32_t>(effect))};
}

[[nodiscard]] inline bool ValidateLegacyEffectNotification(
    int protocol, std::uint32_t id, std::string_view body) {
    detail::PacketCursor cursor(body);
    switch (id) {
    case 28: return ReadLegacyMobEffect(cursor, protocol).supported && cursor.finished();
    case 130: return IsLegacyMobEffect(protocol, cursor.little32()) && cursor.finished();
    default: return false;
    }
}

} // namespace magicstar::packet_adapters
