#pragma once

#include "MagicStar/PacketAdapters/P120/P671ResourcePacks.h"

namespace magicstar::packet_adapters {

inline constexpr int kP662Protocol = 662;
inline constexpr std::string_view kP662BaseGameVersion = "1.20.70";
using P662PackServerPacket = P671PackServerPacket;

namespace detail {

[[nodiscard]] inline bool WriteP662EmptyPackStack(std::string_view checked671, std::string& output) {
    // The 662 and 671 serializers agree on the empty stack except for the
    // last editor-packs boolean (introduced in 671) and the client base version.
    // Check the complete shared representation before changing either.
    constexpr std::string_view reference("\0\0\0\x07" "1.20.80" "\0\0\0\0\0\0", 17);
    if (checked671 != reference) return false;

    std::string projected(3, '\0'); // optional, no behavior or texture packs
    wire::appendVarUInt32(projected, static_cast<std::uint32_t>(kP662BaseGameVersion.size()));
    projected.append(kP662BaseGameVersion);
    projected.append(5, '\0'); // LE32 experiment count, previously-toggled Boolean
    output.swap(projected);
    return true;
}

[[nodiscard]] inline bool IsP662EmptyPackInfo(std::string_view body) {
    return body == std::string_view("\0\0\0\0\0\0\0\0\0", 9);
}

} // namespace detail

[[nodiscard]] inline bool ProjectP2225ResourcePacksInfoToP662(
    std::string_view body, std::string& output) {
    std::string projected;
    if (!ProjectP2225ResourcePacksInfoToP671(body, projected) || !detail::IsP662EmptyPackInfo(projected))
        return false;
    output.swap(projected);
    return true;
}

[[nodiscard]] inline bool ProjectP2225ResourcePackStackToP662(
    std::string_view body, std::string& output) {
    std::string checked671;
    return ProjectP2225ResourcePackStackToP671(body, checked671) &&
           detail::WriteP662EmptyPackStack(checked671, output);
}

// A separate, dormant 662 transaction. Handshakes remain the genuine,
// encrypted BDS transport; this class never sees the opaque #3 body or decides
// authentication. Use only after selecting the same authorized generation.
// As for 671, abandon this transaction on native send failure.
class P662PackExchange {
public:
    [[nodiscard]] bool beginNativeHandshakeSend() {
        return phase_.beginNativeHandshakeSend();
    }

    [[nodiscard]] bool acceptClientHandshakeReply(std::string_view frame) {
        return phase_.acceptClientHandshakeReply(frame);
    }

    [[nodiscard]] bool stackConfirmed() const { return phase_.stackConfirmed(); }

    [[nodiscard]] bool prepareNativeSend(
        P662PackServerPacket packet, std::string_view body, std::string& output) {
        auto next = phase_;
        std::string checked671;
        if (!next.prepareNativeSend(packet, body, checked671)) return false;
        if (packet == P662PackServerPacket::Stack) {
            if (!detail::WriteP662EmptyPackStack(checked671, output)) return false;
        } else {
            if (packet == P662PackServerPacket::Info && !detail::IsP662EmptyPackInfo(checked671)) return false;
            output.swap(checked671);
        }
        phase_ = next;
        return true;
    }

    [[nodiscard]] bool forwardClientReply(std::string_view frame, std::string& output) {
        // 662 #8 has the same one-byte response and LE16 list count; 662 #129
        // is the same single Boolean. Neither can advance native auth.
        return phase_.forwardClientReply(frame, output);
    }

private:
    P671PackExchange phase_;
};

} // namespace magicstar::packet_adapters
