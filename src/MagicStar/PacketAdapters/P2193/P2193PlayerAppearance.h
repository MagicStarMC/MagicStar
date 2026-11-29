#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/P2168/P2168BossEvent.h"

namespace magicstar::packet_adapters {

enum class P2193BossEventKind { Malformed, Notification, Request };

[[nodiscard]] inline P2193BossEventKind InspectP2193BossEvent(std::string_view body) {
    std::size_t offset = 0;
    if (!wire::readVarUInt<std::uint64_t>(body, offset)) return P2193BossEventKind::Malformed;

    // This ID belongs to the boss. The native handler owns player resolution.
    const auto action = detail::ReadBossEventAction(body.substr(offset));
    if (!action) return P2193BossEventKind::Malformed;
    return detail::IsBossEventRequest(*action) ? P2193BossEventKind::Request
                                               : P2193BossEventKind::Notification;
}

} // namespace magicstar::packet_adapters
