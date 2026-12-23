#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP120PlainTitlePacketId = 88;

// Clientbound-only, for the original native server send to the current
// authenticated player. Do not remove any actual filtering decision.
[[nodiscard]] inline bool ProjectP2225PlainTitleToP120(
    std::uint32_t protocol, std::string_view body, std::string& output) {
    if ((protocol != 671 && protocol != 662) || body.size() > 8192) return false;

    detail::PacketCursor cursor(body);
    const auto action = cursor.signed32();
    const auto text = cursor.readString();
    for (unsigned i = 0; i < 3; ++i) (void)cursor.signed32(); // Keep native timing as supplied.
    const auto xuid = cursor.readString();
    const auto platform = cursor.readString();
    const auto legacyEnd = cursor.offset();
    const auto filtered = cursor.readString();
    if (!cursor.finished() || action < 0 || action > 5 || !xuid.empty() || !platform.empty() ||
        filtered != text) return false;

    // Control packets have no title text in this narrow profile. The older
    // client can present the same message only if the two native choices
    // were already identical, even if one was the empty string.
    const bool display = action >= 2 && action <= 4;
    if (!display && !text.empty()) return false;
    output.assign(body.substr(0, legacyEnd));
    return true;
}

} // namespace magicstar::packet_adapters
