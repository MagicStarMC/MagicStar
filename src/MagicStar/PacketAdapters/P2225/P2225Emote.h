#pragma once

#include "MagicStar/Common/PacketCursor.h"

#include <optional>
#include <string>

namespace magicstar::packet_adapters {
namespace detail {

struct EmoteFields {
    std::uint64_t runtime;
    std::size_t durationStart;
    std::size_t durationEnd;
    std::uint8_t flags;
};

enum class EmoteLayout { Before729, WithDuration };

[[nodiscard]] inline std::optional<EmoteFields> ReadEmote(std::string_view body, EmoteLayout layout) {
    if (body.size() > 1024 * 1024) return std::nullopt;
    PacketCursor cursor(body);
    const auto runtime = cursor.var64();
    cursor.string();
    const auto start = cursor.offset();
    if (layout == EmoteLayout::WithDuration) cursor.var32();
    const auto end = cursor.offset();
    cursor.string();
    cursor.string();
    const auto flags = cursor.byte();
    if (!cursor.finished() || !runtime || flags > 3) return std::nullopt;
    return EmoteFields{runtime, start, end, flags};
}

} // namespace detail

[[nodiscard]] inline bool ValidateEmoteRequest(std::string_view body, std::uint64_t runtime) {
    const auto fields = detail::ReadEmote(body, detail::EmoteLayout::WithDuration);
    return fields && fields->runtime == runtime && !(fields->flags & 1);
}

[[nodiscard]] inline bool ValidateEmoteBroadcast(std::string_view body) {
    const auto fields = detail::ReadEmote(body, detail::EmoteLayout::WithDuration);
    return fields && (fields->flags & 1);
}

[[nodiscard]] inline bool ConvertP712EmoteToP2225(
    std::string_view body, std::uint64_t runtime, std::string& output) {
    const auto fields = detail::ReadEmote(body, detail::EmoteLayout::Before729);
    if (!fields || fields->runtime != runtime || (fields->flags & 1)) return false;
    // Pre-1.21.30 clients do not supply a tick count.
    std::string converted(body);
    converted.insert(fields->durationStart, 1, '\0');
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP2225EmoteToP712(std::string_view body, std::string& output) {
    const auto fields = detail::ReadEmote(body, detail::EmoteLayout::WithDuration);
    if (!fields || !(fields->flags & 1)) return false;
    std::string converted(body);
    converted.erase(fields->durationStart, fields->durationEnd - fields->durationStart);
    output.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
