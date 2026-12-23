#pragma once

#include "MagicStar/PacketAdapters/P120/P649ResourcePacks.h"

namespace magicstar::packet_adapters {

inline constexpr int kP622Protocol = 622;
inline constexpr std::string_view kP622BaseGameVersion = "1.20.40";
using P622PackServerPacket = P662PackServerPacket;

namespace detail {
struct P622ShortPackProfile {
    static constexpr auto baseGameVersion = kP622BaseGameVersion;
};
} // namespace detail

// Independently pinned 622 short empty #6/#7 and exact #4/#8/#129 framing.
// Profile-specific state owns no peer, verifier, or permission decision.
using P622PackExchange = detail::P120ShortPackExchange<detail::P622ShortPackProfile>;

[[nodiscard]] inline bool ProjectP2225ResourcePacksInfoToP622(std::string_view body, std::string& output) {
    std::string checked662;
    return ProjectP2225ResourcePacksInfoToP662(body, checked662) &&
           detail::WriteP120ShortEmptyPackInfo(checked662, output);
}

[[nodiscard]] inline bool ProjectP2225ResourcePackStackToP622(std::string_view body, std::string& output) {
    std::string checked662;
    return ProjectP2225ResourcePackStackToP662(body, checked662) &&
           detail::WriteP120ShortEmptyPackStack(checked662, kP622BaseGameVersion, output);
}

} // namespace magicstar::packet_adapters
