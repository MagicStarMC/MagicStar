#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P2225/P2225TextReader.h"

namespace magicstar::packet_adapters {

// Offline wire building blocks only. These functions do not register, select,
// or admit protocol 671. The caller supplies a separately verified item table.
[[nodiscard]] inline StartGameConversionStatus ConvertP2225VanillaStartGameToP671(
    std::string_view body, std::string& output, P975StartGameSourceMetadata& source,
    P975DefinitionSha256 sha256, std::string_view embeddedItems) {
    if (!detail::ValidateP121EmbeddedItemRegistry(embeddedItems))
        return StartGameConversionStatus::UnsupportedWorld;
    return ConvertP2225StartGameToP975Vanilla(
        body, output, source, {0, false}, sha256, detail::LegacyStartGameLayout::P671, embeddedItems);
}

// 671 omits the container type byte. On ingress the type must come from the
// server's open-container record for the current connection generation.
struct P671OpenContainer {
    std::uint8_t windowId;
    std::uint8_t type;
};

[[nodiscard]] inline bool ConvertP685ContainerCloseToP671(std::string_view body, std::string& output) {
    detail::PacketCursor cursor(body);
    const auto window = cursor.byte();
    cursor.byte(); // Container type is not representable on 671.
    const bool serverInitiated = cursor.boolean();
    if (!cursor.finished()) return false;

    std::string converted{static_cast<char>(window), static_cast<char>(serverInitiated)};
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP671ContainerCloseToP685(
    std::string_view body, P671OpenContainer opened, std::string& output) {
    detail::PacketCursor cursor(body);
    const auto window = cursor.byte();
    const bool serverInitiated = cursor.boolean();
    if (!cursor.finished() || serverInitiated || window != opened.windowId) return false;

    std::string converted{static_cast<char>(window), static_cast<char>(opened.type), '\0'};
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP2225TextToP671(std::string_view body, std::string& output) {
    if (body.size() > 512U * 1024U || !detail::ReadText(body, detail::TextLayout::Fixed2225)) return false;
    detail::PacketCursor cursor(body);
    const bool translated = cursor.boolean();
    const auto category = cursor.byte();
    const auto type = cursor.byte();
    const auto fields = cursor.offset();
    if (category == 1) cursor.string();
    const auto messageAt = cursor.offset();
    cursor.string(); // Message
    const auto afterMessage = cursor.offset();
    if (category == 2) {
        const auto count = cursor.var32(); // ReadText bounded this count to four.
        for (std::uint32_t index = 0; index < count; ++index) cursor.string();
    }
    cursor.string(); // XUID
    cursor.string(); // Platform chat ID
    const auto end = cursor.offset();
    const bool hasFiltered = cursor.boolean();
    const auto filtered = hasFiltered ? cursor.readString() : std::string_view{};
    if (!cursor.finished() || (hasFiltered && filtered.empty())) return false;

    std::string converted{static_cast<char>(type), static_cast<char>(translated)};
    if (hasFiltered) {
        // 671 has no second representation; send only the native moderated
        // text. Don't fall back to the original in case it was withheld.
        converted.append(body.substr(fields, messageAt - fields));
        wire::appendVarUInt32(converted, static_cast<std::uint32_t>(filtered.size()));
        converted.append(filtered);
        converted.append(body.substr(afterMessage, end - afterMessage));
    } else {
        converted.append(body.substr(fields, end - fields));
    }
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP671TextToP2225(std::string_view body, std::string& output) {
    if (body.size() > 512U * 1024U) return false;
    detail::PacketCursor cursor(body);
    if (cursor.byte() != 1) return false; // Client chat only.
    const bool translated = cursor.boolean();
    const auto fields = cursor.offset();
    cursor.string(); // Source name
    cursor.string(); // Message
    cursor.string(); // XUID
    cursor.string(); // Platform chat ID
    if (!cursor.finished()) return false;

    std::string converted{static_cast<char>(translated), '\1', '\1'};
    converted.append(body.substr(fields));
    converted.push_back('\0'); // No filtered-message optional on this wire version.
    if (!detail::ReadText(converted, detail::TextLayout::Fixed2225)) return false;
    output.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
