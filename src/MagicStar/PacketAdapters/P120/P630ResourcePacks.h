#pragma once

#include "MagicStar/PacketAdapters/P120/P649ResourcePacks.h"

namespace magicstar::packet_adapters {

inline constexpr int kP630Protocol = 630;
inline constexpr std::string_view kP630BaseGameVersion = "1.20.50";
using P630PackServerPacket = P662PackServerPacket;

namespace detail {
struct P630ShortPackProfile {
    static constexpr auto baseGameVersion = kP630BaseGameVersion;
};
} // namespace detail

// The independently pinned 630 #6/#7/#8/#129 formats match the 649 shapes,
// not its version label. The exchange never decides identity or admission.
using P630PackExchange = detail::P120ShortPackExchange<detail::P630ShortPackProfile>;

[[nodiscard]] inline bool ProjectP2225ResourcePacksInfoToP630(std::string_view body, std::string& output) {
    std::string checked662;
    return ProjectP2225ResourcePacksInfoToP662(body, checked662) &&
           detail::WriteP120ShortEmptyPackInfo(checked662, output);
}

[[nodiscard]] inline bool ProjectP2225ResourcePackStackToP630(std::string_view body, std::string& output) {
    std::string checked662;
    return ProjectP2225ResourcePackStackToP662(body, checked662) &&
           detail::WriteP120ShortEmptyPackStack(checked662, kP630BaseGameVersion, output);
}

} // namespace magicstar::packet_adapters
