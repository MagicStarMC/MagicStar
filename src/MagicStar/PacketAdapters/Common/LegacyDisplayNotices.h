#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/LegacyMobEffect.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P2225/P2225SoundReader.h"

#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP2225InputLockMask = 0x1ff6U;
inline constexpr std::uint32_t kCameraAndMovementLocks = 0x06U;

// Before 944 each recipient needs their own server-side position, including
// when clearing a lock. A snapshot with only newer flags must clear prior
// camera/movement locks without widening the requested restrictions.
[[nodiscard]] inline bool ProjectPositionedInputLocks(
    int protocol, std::string_view body, const std::array<float, 3>& position, std::string& output) {
    if (protocol != 924 && !P121ReadinessBit(protocol)) return false;
    detail::PacketCursor cursor(body);
    const auto locks = cursor.var32();
    if (!cursor.finished() || (locks & ~kP2225InputLockMask)) return false;
    std::string converted(1, static_cast<char>(locks & kCameraAndMovementLocks));
    for (float axis : position) {
        if (!std::isfinite(axis) || std::abs(axis) > 30000000.0f) return false;
        const auto bits = std::bit_cast<std::uint32_t>(axis);
        for (unsigned shift = 0; shift < 32; shift += 8)
            converted.push_back(static_cast<char>((bits >> shift) & 0xffU));
    }
    output.swap(converted);
    return true;
}

// Native 2225 S2C bodies. Form replies (101) and settings requests (102) belong
// to the request path even when their payloads resemble a notification.
[[nodiscard]] inline bool ProjectLegacyDisplayNotice(
    int protocol, std::uint32_t id, std::string_view body, std::string& output) {
    if (protocol != 975 && protocol != 944 && protocol != 924 && !P121ReadinessBit(protocol)) return false;
    if (body.size() > 1024U * 1024U) return false;
    detail::PacketCursor cursor(body);
    switch (id) {
    case 87: { // StopSound
        if (body.size() > kP2225SoundBodyBudget) return false;
        const auto name = cursor.readString();
        const bool all = cursor.boolean();
        const bool music = cursor.boolean();
        if (!cursor.finished() || (name.empty() && !all && !music)) return false;
        // A music-specific stop has no equivalent in the two-field v1.38/39 packet.
        if (protocol < 712) {
            if (music && !all) return false;
            body.remove_suffix(1);
        }
        break;
    }
    case 88: { // SetTitle
        const auto action = cursor.signed32();
        const auto text = cursor.offset();
        cursor.string();
        const auto durations = cursor.offset();
        cursor.vars(3);
        cursor.string(); // XUID
        cursor.string(); // PlatformOnlineID
        const auto filtered = cursor.offset();
        const auto replacement = cursor.readString();
        if (!cursor.finished() || action < 0 || action > 8) return false;
        if (protocol < 712) {
            // v1.40 introduced a second text field. Older clients cannot select
            // the filtered version, so send it as the only text when available.
            if (!replacement.empty()) {
                std::string converted(body.substr(0, text));
                converted.append(body.substr(filtered));
                converted.append(body.substr(durations, filtered - durations));
                output.swap(converted);
                return true;
            }
            body = body.substr(0, filtered);
        }
        break;
    }
    case 100: // ModalFormRequest
    case 103: // ServerSettingsResponse
        cursor.var32();
        // The native server owns the JSON. Both clients consume an opaque byte slice.
        if (cursor.readString().empty()) return false;
        break;
    case 104: { // ShowProfile
        const auto xuid = cursor.readString();
        if (xuid.empty()) return false;
        std::uint64_t value{};
        const auto end = xuid.data() + xuid.size();
        const auto parsed = std::from_chars(xuid.data(), end, value);
        if (parsed.ec != std::errc{} || parsed.ptr != end || !value) return false;
        break;
    }
    case 106: // RemoveObjective
        if (cursor.readString().empty()) return false;
        break;
    case 107: { // SetDisplayObjective
        const auto slot = cursor.readString();
        if (slot != "sidebar" && slot != "belowname" && slot != "list") return false;
        cursor.string(); // Empty objective clears the slot.
        cursor.string();
        cursor.string();
        const auto order = cursor.signed32();
        if (order < 0 || order > 1) return false;
        break;
    }
    case 130: // OnScreenTextureAnimation
        if (!IsLegacyMobEffect(protocol, cursor.little32())) return false;
        break;
    case 176: // PlayerStartItemCooldown
        if (cursor.readString().empty() || cursor.signed32() < 0) return false;
        break;
    case 179: // TickingAreasLoadStatus
        cursor.boolean();
        break;
    case 186: // ToastRequest
        cursor.string();
        cursor.string();
        break;
    case 196: { // UpdateClientInputLocks
        // Through 924 the server must also supply the player's position. 944
        // only knows camera/movement. 975 adds bits 4..12, leaving bit 3 unused.
        if (protocol < 944) return false;
        const auto locks = cursor.var32();
        if (!cursor.finished() || (locks & ~kP2225InputLockMask)) return false;
        if (protocol == 944) {
            output.assign(1, static_cast<char>(locks & kCameraAndMovementLocks));
            return true;
        }
        break;
    }
    case 310: // ClientboundCloseForm
        if (protocol < 686) return false;
        break;
    default:
        return false;
    }
    if (!cursor.finished()) return false;
    output.assign(body);
    return true;
}

} // namespace magicstar::packet_adapters
