#pragma once

#include "MagicStar/PacketAdapters/P120/P649ResourcePacks.h"

namespace magicstar::packet_adapters {

inline constexpr int kP618Protocol = 618;
inline constexpr std::string_view kP618BaseGameVersion = "1.20.30";
using P618PackServerPacket = P662PackServerPacket;

namespace detail {
struct P618ShortPackProfile {
    static constexpr auto baseGameVersion = kP618BaseGameVersion;
};
} // namespace detail

// Independently proved by old 618 gophertunnel and PocketMine codecs. The
// state machine still requires the real BDS #3/#4 and genuine LoginSuccess;
// it cannot create an authenticated session or negotiate a protocol.
using P618PackExchange = detail::P120ShortPackExchange<detail::P618ShortPackProfile>;

[[nodiscard]] inline bool ProjectP2225ResourcePacksInfoToP618(std::string_view body, std::string& output) {
    std::string checked;
    return ProjectP2225ResourcePacksInfoToP662(body, checked) &&
           detail::WriteP120ShortEmptyPackInfo(checked, output);
}

[[nodiscard]] inline bool ProjectP2225ResourcePackStackToP618(std::string_view body, std::string& output) {
    std::string checked;
    return ProjectP2225ResourcePackStackToP662(body, checked) &&
           detail::WriteP120ShortEmptyPackStack(checked, kP618BaseGameVersion, output);
}

} // namespace magicstar::packet_adapters
