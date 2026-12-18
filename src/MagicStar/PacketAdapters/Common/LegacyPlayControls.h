#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2168/P2168BossEvent.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ConvertLegacyBossRequestToP2225(
    std::string_view body, std::optional<std::int64_t> playerUniqueId, std::string& output) {
    if (!playerUniqueId || *playerUniqueId == -1) return false;
    detail::PacketCursor cursor(body);
    cursor.signed64();
    const auto boss = body.substr(0, cursor.offset());
    const auto action = cursor.var32();
    if (action > 8 || !detail::IsBossEventRequest(static_cast<std::uint8_t>(action)) ||
        cursor.signed64() != *playerUniqueId || !cursor.finished()) return false;

    // From 2193 the sender is implicit. Even requests carry both titles,
    // health, colour and overlay in the fixed server layout.
    std::string converted(boss);
    converted.push_back(static_cast<char>(action));
    converted.append(8, '\0');
    output.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
