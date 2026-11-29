#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"

namespace magicstar::packet_adapters::detail {

enum class TextLayout { Fixed2225, PreviewWithQueue };

struct TextView {
    std::uint8_t type;
    std::optional<std::size_t> queue_offset;
    bool queued = false;
};

[[nodiscard]] inline std::optional<TextView> ReadText(std::string_view body, TextLayout layout) {
    PacketCursor cursor(body);
    cursor.boolean();
    const auto category = cursor.byte();
    const auto type = cursor.byte();
    switch (type) {
    case 0:  // Raw
    case 5:  // Tip
    case 6:  // System
    case 9:  // Object whisper
    case 10: // Object
    case 11: // Object announcement
        if (category != 0) return std::nullopt;
        break;
    case 1: // Chat
    case 7: // Whisper
    case 8: // Announcement
        if (category != 1 || cursor.readString().size() > 256) return std::nullopt;
        break;
    case 2: // Translation
    case 3: // Popup
    case 4: // Jukebox popup
        if (category != 2) return std::nullopt;
        break;
    default:
        return std::nullopt;
    }
    const auto message = cursor.readString();
    if (message.empty() || message.size() > 65536) return std::nullopt;

    TextView view{type, std::nullopt};
    if (category == 2) {
        const auto parameters = cursor.var32();
        if (parameters > 4) return std::nullopt;
        for (std::uint32_t index = 0; index < parameters && cursor.valid(); ++index)
            cursor.string();
        view.queue_offset = cursor.offset();
        if (layout == TextLayout::PreviewWithQueue) view.queued = cursor.boolean();
    }
    if (cursor.readString().size() > 64 || cursor.readString().size() > 256) return std::nullopt;
    if (cursor.boolean() && cursor.readString().size() > 65536) return std::nullopt;
    if (!cursor.finished()) return std::nullopt;
    return view;
}

} // namespace magicstar::packet_adapters::detail
