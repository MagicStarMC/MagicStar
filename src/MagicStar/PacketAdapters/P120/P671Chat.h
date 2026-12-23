#pragma once

#include "MagicStar/PacketAdapters/P120/P671Packets.h"
#include "MagicStar/Runtime/P671ChatIdentity.h"

#include <algorithm>

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP671ChatPacketId = 9;
inline constexpr std::size_t kP671ChatFrameBudget = 512;

// The caller has projected a single, authenticated self-only #63 add from the
// real native server, with matching UUID and actor ID. Read only its author
// claims, not the rest of the skin data, and don't change identity on failure.
[[nodiscard]] inline std::optional<P671ChatIdentity> ReadP671SelfChatIdentity(std::string_view body) {
    detail::PacketCursor cursor(body);
    if (cursor.byte() != 0 || cursor.var32() != 1) return std::nullopt;
    cursor.skip(16);
    if (cursor.signed64() == 0) return std::nullopt;
    const auto name = cursor.readString();
    const auto xuid = cursor.readString();
    if (!cursor.valid() || name.empty() || name.size() > 64 || xuid.empty() || xuid.size() > 20 ||
        !std::all_of(xuid.begin(), xuid.end(), [](char ch) { return ch >= '0' && ch <= '9'; }))
        return std::nullopt;
    return P671ChatIdentity{std::string(name), std::string(xuid)};
}

namespace detail {

[[nodiscard]] inline bool IsP671PlainChat(std::string_view text) {
    const auto first = text.find_first_not_of(' ');
    if (first == std::string_view::npos || text[first] == '/' || text.size() > 256) return false;
    std::size_t at = 0;
    while (at < text.size()) {
        const auto lead = static_cast<std::uint8_t>(text[at++]);
        if (lead < 0x80) {
            if (lead < 0x20 || lead == 0x7f) return false;
            continue;
        }
        unsigned continuation;
        unsigned code;
        unsigned minimum;
        if (lead >= 0xc2 && lead <= 0xdf) {
            continuation = 1; code = lead & 0x1fU; minimum = 0x80;
        } else if (lead >= 0xe0 && lead <= 0xef) {
            continuation = 2; code = lead & 0x0fU; minimum = 0x800;
        } else if (lead >= 0xf0 && lead <= 0xf4) {
            continuation = 3; code = lead & 0x07U; minimum = 0x10000;
        } else {
            return false;
        }
        if (continuation > text.size() - at) return false;
        for (unsigned i = 0; i < continuation; ++i) {
            const auto byte = static_cast<std::uint8_t>(text[at++]);
            if ((byte & 0xc0U) != 0x80U) return false;
            code = (code << 6) | (byte & 0x3fU);
        }
        if (code < minimum || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff) ||
            (code >= 0x80 && code <= 0x9f) || code == 0x2028 || code == 0x2029) return false;
    }
    return true;
}

} // namespace detail

// Native Text handling still owns permission, anti-spam and moderation.
// Never let a legacy sender fill modern localization/filter or author fields
// that the real authenticated self-roster did not establish.
[[nodiscard]] inline bool ProjectP671SelfChatToP2225(
    std::string_view frame, const P671ChatIdentity& self, std::string& target) {
    if (frame.size() > kP671ChatFrameBudget || frame.empty() ||
        static_cast<std::uint8_t>(frame.front()) != kP671ChatPacketId ||
        self.name.empty() || self.xuid.empty()) return false;
    const auto body = frame.substr(1);
    detail::PacketCursor cursor(body);
    if (cursor.byte() != 1 || cursor.boolean()) return false;
    const auto name = cursor.readString();
    const auto message = cursor.readString();
    const auto xuid = cursor.readString();
    const auto platform = cursor.readString();
    if (!cursor.finished() || !platform.empty() ||
        (!name.empty() && name != self.name) || (!xuid.empty() && xuid != self.xuid) ||
        !detail::IsP671PlainChat(message)) return false;
    std::string projected;
    if (!ConvertP671TextToP2225(body, projected)) return false;
    projected.insert(0, 1, static_cast<char>(kP671ChatPacketId));
    target.swap(projected);
    return true;
}

} // namespace magicstar::packet_adapters
