#pragma once

#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/P662ResourcePacks.h"

namespace magicstar::packet_adapters {

inline constexpr int kP649Protocol = 649;
inline constexpr std::string_view kP649BaseGameVersion = "1.20.60";
using P649PackServerPacket = P662PackServerPacket;

namespace detail {

// 662 introduced HasAddons; 630/649 can omit it only when the entire
// checked 662 offer is the supported optional empty profile.
template <bool CarriesPackUrlCount = true>
[[nodiscard]] inline bool WriteP120ShortEmptyPackInfo(std::string_view checked662, std::string& output) {
    if (!IsP662EmptyPackInfo(checked662)) return false;
    // 594's independently checked offer predates the trailing URL count.
    output.assign(CarriesPackUrlCount ? 8 : 7, '\0');
    return true;
}

// Pinned 649 and 662 marshal the optional empty stack identically. Only
// the client's base version value differs; reject any unproved record.
[[nodiscard]] inline bool WriteP120ShortEmptyPackStack(
    std::string_view checked662, std::string_view targetVersion, std::string& output) {
    constexpr std::string_view reference("\0\0\0\x07" "1.20.70" "\0\0\0\0\0", 16);
    if (checked662 != reference) return false;
    std::string projected(3, '\0');
    wire::appendVarUInt32(projected, static_cast<std::uint32_t>(targetVersion.size()));
    projected.append(targetVersion);
    projected.append(5, '\0');
    output.swap(projected);
    return true;
}

} // namespace detail

[[nodiscard]] inline bool ProjectP2225ResourcePacksInfoToP649(std::string_view body, std::string& output) {
    std::string checked662;
    return ProjectP2225ResourcePacksInfoToP662(body, checked662) &&
           detail::WriteP120ShortEmptyPackInfo(checked662, output);
}

[[nodiscard]] inline bool ProjectP2225ResourcePackStackToP649(std::string_view body, std::string& output) {
    std::string checked662;
    return ProjectP2225ResourcePackStackToP662(body, checked662) &&
           detail::WriteP120ShortEmptyPackStack(checked662, kP649BaseGameVersion, output);
}

namespace detail {

// Session-specific profiles decide between independently checked short
// optional-empty shapes. Never infer a URL-count field from packet length.
template <class Profile, bool CarriesPackUrlCount = true>
class P120ShortPackExchange {
public:
    [[nodiscard]] bool beginNativeHandshakeSend() { return phase_.beginNativeHandshakeSend(); }
    [[nodiscard]] bool acceptClientHandshakeReply(std::string_view frame) {
        return phase_.acceptClientHandshakeReply(frame);
    }
    [[nodiscard]] bool stackConfirmed() const { return phase_.stackConfirmed(); }

    [[nodiscard]] bool prepareNativeSend(P662PackServerPacket packet, std::string_view body, std::string& output) {
        auto next = phase_;
        std::string checked662;
        if (!next.prepareNativeSend(packet, body, checked662)) return false;
        if (packet == P662PackServerPacket::Info) {
            if (!detail::WriteP120ShortEmptyPackInfo<CarriesPackUrlCount>(checked662, output)) return false;
        } else if (packet == P662PackServerPacket::Stack) {
            if (!detail::WriteP120ShortEmptyPackStack(checked662, Profile::baseGameVersion, output)) return false;
        } else {
            output.swap(checked662);
        }
        phase_ = next;
        return true;
    }

    [[nodiscard]] bool forwardClientReply(std::string_view frame, std::string& output) {
        return phase_.forwardClientReply(frame, output);
    }

private:
    P662PackExchange phase_;
};

struct P649ShortPackProfile {
    static constexpr auto baseGameVersion = kP649BaseGameVersion;
};

} // namespace detail

using P649PackExchange = detail::P120ShortPackExchange<detail::P649ShortPackProfile>;

} // namespace magicstar::packet_adapters
