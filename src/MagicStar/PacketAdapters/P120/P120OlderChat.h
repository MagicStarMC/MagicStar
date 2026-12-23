#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#include "MagicStar/PacketAdapters/P120/P671Chat.h"
#include "MagicStar/Runtime/P120OlderChatIdentity.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP120OlderChatPacketId = 9;
inline constexpr std::size_t kP120OlderChatFrameBudget = 512;
inline constexpr std::size_t kP120OlderNativeChatBudget = 4096;

// These seven independently pinned Chat encoders have the same regular
// #9 layout. This list grants no login, transport or world permission.
[[nodiscard]] constexpr bool HasP120OlderPlainChat(int protocol) noexcept {
    switch (protocol) {
    case 589: case 594: case 618: case 622: case 630: case 649: case 662: return true;
    default: return false;
    }
}

namespace detail {

[[nodiscard]] inline bool ValidP120OlderChatAuthor(std::string_view name, std::string_view xuid) {
    if (name.empty() || name.size() > 64 || xuid.empty() || xuid.size() > 20 ||
        !IsP671PlainChat(name)) return false;
    std::uint64_t id = 0;
    const auto result = std::from_chars(xuid.data(), xuid.data() + xuid.size(), id);
    return result.ec == std::errc{} && result.ptr == xuid.data() + xuid.size() && id != 0;
}

[[nodiscard]] constexpr bool IsP120OlderChatSpace(unsigned scalar) {
    return scalar == 0x20 || scalar == 0xa0 || scalar == 0x1680 ||
        (scalar >= 0x2000 && scalar <= 0x200a) || scalar == 0x202f ||
        scalar == 0x205f || scalar == 0x3000;
}

// Decode only the first meaningful scalar after common Unicode spaces.
// The full string has already been validated by the existing UTF-8 guard.
// Leading invisible format characters are not accepted as a way to hide
// a command introducer. Embedded ordinary Unicode text is preserved.
[[nodiscard]] inline bool P120OlderChatHasPlainPrefix(std::string_view text) {
    if (!IsP671PlainChat(text)) return false;
    std::size_t at = 0;
    while (at < text.size()) {
        const auto lead = static_cast<std::uint8_t>(text[at++]);
        unsigned scalar = lead;
        if (lead >= 0x80) {
            const unsigned n = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
            scalar = lead & (n == 1 ? 0x1fU : n == 2 ? 0x0fU : 0x07U);
            for (unsigned j = 0; j < n; ++j)
                scalar = (scalar << 6) | (static_cast<std::uint8_t>(text[at++]) & 0x3fU);
        }
        if (IsP120OlderChatSpace(scalar)) continue;
        if (scalar == 0x2f || scalar == 0xff0f || scalar == 0x2044 || scalar == 0x2215 ||
            scalar == 0xad || scalar == 0x34f || scalar == 0x61c || scalar == 0x180e ||
            (scalar >= 0x200b && scalar <= 0x200f) || (scalar >= 0x202a && scalar <= 0x202e) ||
            (scalar >= 0x2060 && scalar <= 0x206f) || scalar == 0xfeff) return false;
        return true;
    }
    return false;
}

inline void AppendP120ChatString(std::string& out, std::string_view value) {
    wire::appendVarUInt32(out, static_cast<std::uint32_t>(value.size()));
    out.append(value);
}

} // namespace detail

// This only bounds the BDS-observed claims. It cannot obtain or authenticate
// a player; that remains with the original native Player and world session.
[[nodiscard]] inline std::optional<P120OlderChatIdentity> MakeP120OlderChatIdentity(
    std::string_view verifiedName, std::string_view verifiedXuid) {
    if (!detail::ValidP120OlderChatAuthor(verifiedName, verifiedXuid)) return std::nullopt;
    return P120OlderChatIdentity{std::string(verifiedName), std::string(verifiedXuid)};
}

[[nodiscard]] inline bool ProjectP120OlderChatToP2225(
    int protocol, std::string_view frame, const P120OlderChatIdentity& author, std::string& target) {
    if (!HasP120OlderPlainChat(protocol) || frame.size() > kP120OlderChatFrameBudget ||
        frame.empty() || static_cast<std::uint8_t>(frame.front()) != kP120OlderChatPacketId ||
        !detail::ValidP120OlderChatAuthor(author.name, author.xuid)) return false;

    detail::PacketCursor cursor(frame.substr(1));
    if (cursor.byte() != 1 || cursor.boolean()) return false; // Untranslated public player Chat only.
    const auto claimedName = cursor.readString();
    const auto message = cursor.readString();
    const auto claimedXuid = cursor.readString();
    const auto platform = cursor.readString();
    if (!cursor.finished() || !platform.empty() ||
        (!claimedName.empty() && claimedName != author.name) ||
        (!claimedXuid.empty() && claimedXuid != author.xuid) ||
        !detail::P120OlderChatHasPlainPrefix(message)) return false;

    std::string modern("\0\x01\x01", 3);
    detail::AppendP120ChatString(modern, author.name);
    detail::AppendP120ChatString(modern, message);
    detail::AppendP120ChatString(modern, author.xuid);
    modern.append(2, '\0'); // Empty platform and no client-supplied filtered message.
    if (!detail::ReadText(modern, detail::TextLayout::Fixed2225)) return false;
    modern.insert(0, 1, static_cast<char>(kP120OlderChatPacketId));
    target.swap(modern);
    return true;
}

// Only material actually sent as ordinary Chat by native BDS is projected.
// These layouts have no extra filtered field, so use BDS's moderated text
// (and never fall back if that replacement was withheld).
[[nodiscard]] inline bool ProjectP2225ChatToP120Older(
    int protocol, std::string_view body, std::string& target) {
    return HasP120OlderPlainChat(protocol) && body.size() <= kP120OlderNativeChatBudget &&
        body.starts_with(std::string_view("\0\x01\x01", 3)) && ConvertP2225TextToP671(body, target);
}

} // namespace magicstar::packet_adapters
