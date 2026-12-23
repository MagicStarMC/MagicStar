#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/BackendProfile.h"
#include "MagicStar/PacketAdapters/Common/ResourcePackReader.h"

namespace magicstar::packet_adapters {

// LoginSuccess (0) and PlayerSpawn (3) have separate per-connection gates.
[[nodiscard]] constexpr bool IsP120LoginFailure(int status) noexcept {
    return status == 1 || status == 2 || (status >= 4 && status <= 9);
}

// Native LoginSuccess is observed, never generated here. These states track
// pack negotiation on one connection; none changes or grants authentication.
enum class P671PackServerPacket : std::uint8_t { LoginSuccess, Info, Stack };

[[nodiscard]] constexpr std::optional<P671PackServerPacket> P671PackServerKind(std::uint32_t id) {
    switch (id) {
    case 2: return P671PackServerPacket::LoginSuccess;
    case 6: return P671PackServerPacket::Info;
    case 7: return P671PackServerPacket::Stack;
    default: return std::nullopt;
    }
}

// gophertunnel p671 2fcfd735 and p2225 d483610. This is deliberately an
// optional, empty vanilla offer: no templates, pack IDs, URLs or feature flags.
// Do not turn an unknown offer into an empty one.
[[nodiscard]] inline bool ProjectP2225ResourcePacksInfoToP671(
    std::string_view body, std::string& output) {
    if (body.size() > kResourcePackBodyBudget) return false;
    detail::ResourcePackCursor cursor(body);
    bool unsupported = false;
    for (unsigned flag = 0; flag < 4; ++flag) unsupported |= cursor.boolean();
    const auto uuidLow = cursor.fixed64();
    const auto uuidHigh = cursor.fixed64();
    const auto version = cursor.string();
    const auto textureCount = cursor.var32();
    if (!cursor.complete() || unsupported || uuidLow != 0 || uuidHigh != 0 ||
        (!version.empty() && version != "0.0.0") || textureCount != 0) return false;

    // Four false legacy booleans, two zero LE16 counts, then no CDN URLs.
    output.assign(9, '\0');
    return true;
}

[[nodiscard]] inline bool ProjectP2225ResourcePackStackToP671(
    std::string_view body, std::string& output) {
    if (body.size() > kResourcePackBodyBudget) return false;
    detail::ResourcePackCursor cursor(body);
    const bool required = cursor.boolean();
    const auto textureCount = cursor.var32();
    if (!cursor.valid() || required || textureCount != 0) return false;
    const auto version = cursor.string();
    const auto experimentCount = cursor.fixed(4);
    if (!cursor.valid() || experimentCount != 0) return false;
    const bool toggled = cursor.boolean();
    const bool editorPacks = cursor.boolean();
    if (!cursor.complete() || toggled || editorPacks ||
        (!version.empty() && version != "*" && version != backend::kGameVersion &&
         version != backend::kBdsImageVersion)) return false;

    std::string projected(3, '\0'); // optional, no behaviour packs, no texture packs
    constexpr std::string_view oldVersion = "1.20.80";
    wire::appendVarUInt32(projected, static_cast<std::uint32_t>(oldVersion.size()));
    projected.append(oldVersion);
    projected.append(6, '\0'); // LE32 experiments count and two false booleans
    output.swap(projected);
    return true;
}

// The owner serializes all calls under the retained ingress generation lock.
// Prepare the next state before native send to permit a re-entrant reply; a
// failed send must close that generation. Ingress only advances on genuine
// framed client replies. It does not synthesize an exchange for the client.
class P671PackExchange {
    enum class Phase : std::uint8_t {
        AwaitingHandshake, AwaitingHandshakeReply, AwaitingLoginSuccess,
        AwaitingInfo, Offered, ClientReady, StackSent, Complete, Cancelled
    };

public:
    // The caller has the genuine native ServerToClientHandshake packet and
    // an exact current primary session. This method never takes its body.
    [[nodiscard]] bool beginNativeHandshakeSend() {
        if (phase_ != Phase::AwaitingHandshake) return false;
        phase_ = Phase::AwaitingHandshakeReply;
        return true;
    }

    // The unchanged legacy/current packet #4 has no body. Authenticating the
    // encrypted response is BDS's job; forwarding it is not LoginSuccess.
    [[nodiscard]] bool acceptClientHandshakeReply(std::string_view frame) {
        if (phase_ != Phase::AwaitingHandshakeReply || frame != std::string_view("\x04", 1)) return false;
        phase_ = Phase::AwaitingLoginSuccess;
        return true;
    }

    [[nodiscard]] bool stackConfirmed() const { return phase_ == Phase::Complete; }

    [[nodiscard]] bool prepareNativeSend(P671PackServerPacket packet, std::string_view body, std::string& output) {
        switch (packet) {
        case P671PackServerPacket::LoginSuccess:
            // The fixed big-endian zero is only accepted from the BDS sender;
            // in particular, PlayerSpawn is not a substitute for it.
            if (phase_ != Phase::AwaitingLoginSuccess ||
                body != std::string_view("\0\0\0\0", 4))
                return false;
            output.assign(body);
            phase_ = Phase::AwaitingInfo;
            return true;
        case P671PackServerPacket::Info:
            if (phase_ != Phase::AwaitingInfo || !ProjectP2225ResourcePacksInfoToP671(body, output)) return false;
            phase_ = Phase::Offered;
            return true;
        case P671PackServerPacket::Stack:
            if (phase_ != Phase::ClientReady || !ProjectP2225ResourcePackStackToP671(body, output)) return false;
            phase_ = Phase::StackSent;
            return true;
        }
        return false;
    }

    [[nodiscard]] bool forwardClientReply(std::string_view frame, std::string& output) {
        // ClientCacheStatus may arrive just after native LoginSuccess, before
        // the pack offer. The translated world uses the uncached route only.
        if (frame.size() == 3 && frame.substr(0, 2) == std::string_view("\x81\x01", 2)) {
            if (cache_seen_ || phase_ < Phase::AwaitingInfo || phase_ == Phase::Cancelled ||
                static_cast<std::uint8_t>(frame[2]) > 1) return false;
            output.assign("\x81\x01\0", 3);
            cache_seen_ = true;
            return true;
        }
        // Exact primary packet header, legacy byte status, empty LE16 list.
        if (frame.size() != 4 || frame[0] != '\x08' || frame[2] != '\0' || frame[3] != '\0')
            return false;
        const auto status = static_cast<std::uint8_t>(frame[1]);
        Phase next;
        switch (status) {
        case 1: // Refusal is sent as refusal, not acknowledged for the client.
            if (phase_ != Phase::Offered && phase_ != Phase::ClientReady && phase_ != Phase::StackSent)
                return false;
            next = Phase::Cancelled;
            break;
        case 3:
            if (phase_ != Phase::Offered) return false;
            next = Phase::ClientReady;
            break;
        case 4:
            if (phase_ != Phase::StackSent) return false;
            next = Phase::Complete;
            break;
        default: return false; // No packs were offered, so no download request is valid.
        }
        const auto nativeStatus = status - 1U;
        const auto name = detail::kResourcePackResponseNames[nativeStatus];
        std::string projected;
        wire::appendVarUInt32(projected, 8U);
        wire::appendVarUInt32(projected, nativeStatus);
        wire::appendVarUInt32(projected, static_cast<std::uint32_t>(name.size()));
        projected.append(name);
        output.swap(projected);
        phase_ = next;
        return true;
    }

private:
    Phase phase_ = Phase::AwaitingHandshake;
    bool cache_seen_ = false;
};

} // namespace magicstar::packet_adapters
