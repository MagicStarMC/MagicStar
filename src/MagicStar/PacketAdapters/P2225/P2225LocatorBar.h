#pragma once

#include "MagicStar/Common/PacketCursor.h"

#include <optional>
#include <string>

namespace magicstar::packet_adapters {
namespace detail {

// Each field has its own presence byte. The update mask is independent of
// these bytes, including on removal and partial position updates.
struct LocatorWaypoint {
    std::string_view handle;
    std::uint32_t flags;
    std::string_view visibilityAndPosition;
    std::optional<std::string_view> texture;
    std::string_view colourThroughAction;
};

inline bool ReadLocatorBar(std::string_view body, auto&& visit) {
    if (body.size() > 8U * 1024U * 1024U) return false;
    PacketCursor cursor(body);
    const auto count = cursor.count(cursor.var32(), 28);
    if (!cursor.valid() || count > 40000) return false;
    for (std::uint32_t i = 0; i < count; ++i) {
        LocatorWaypoint point{};
        point.handle = cursor.readBytes(16);
        point.flags = cursor.little32();
        const auto position = cursor.offset();
        if (cursor.boolean()) cursor.boolean();
        if (cursor.boolean()) {
            for (int axis = 0; axis < 3; ++axis) cursor.finiteFloat();
            cursor.signed32();
        }
        if (!cursor.valid()) return false;
        point.visibilityAndPosition = body.substr(position, cursor.offset() - position);
        if (cursor.boolean()) point.texture = cursor.readString();
        if (cursor.boolean()) {
            cursor.finiteFloat();
            cursor.finiteFloat();
        }
        const auto colour = cursor.offset();
        if (cursor.boolean()) cursor.skip(4);
        if (cursor.boolean()) cursor.boolean();
        if (cursor.boolean()) cursor.signed64();
        if (cursor.byte() > 3 || !cursor.valid()) return false;
        point.colourThroughAction = body.substr(colour, cursor.offset() - colour);
        if (!visit(point)) return false;
    }
    return cursor.finished();
}

} // namespace detail

[[nodiscard]] inline bool ValidateP2225LocatorBar(std::string_view body) {
    return detail::ReadLocatorBar(body, [](const detail::LocatorWaypoint&) { return true; });
}

[[nodiscard]] inline bool ConvertP2225LocatorBarToP944(std::string_view body, std::string& output) {
    detail::PacketCursor prefix(body);
    (void)prefix.var32();
    if (!prefix.valid()) return false;
    std::string target(body.substr(0, prefix.offset()));
    if (!detail::ReadLocatorBar(body, [&](const detail::LocatorWaypoint& point) {
        if (point.flags & ~0x3fU) return false;
        // 944 has no IconSize bit. Color and ClientPositionAuthority shift down one.
        auto flags = (point.flags & 7U) | ((point.flags & 0x30U) >> 1);
        std::optional<unsigned> icon;
        if (point.texture) {
            auto path = *point.texture;
            constexpr std::string_view dots = "textures/ui/locator_bar_dot_";
            if (path.ends_with(".png")) path.remove_suffix(4);
            if (path.size() == dots.size() + 1 && path.starts_with(dots) &&
                path.back() >= '0' && path.back() <= '3') {
                icon = 2U + static_cast<unsigned>(path.back() - '0');
            } else {
                // A resource-pack path has no stable numeric ID. Keep the previous icon.
                flags &= ~4U;
            }
        }
        target.append(point.handle);
        target.push_back(static_cast<char>(flags));
        target.append(3, '\0');
        target.append(point.visibilityAndPosition);
        target.push_back(icon ? '\1' : '\0');
        if (icon) {
            target.push_back(static_cast<char>(*icon));
            target.append(3, '\0');
        }
        target.append(point.colourThroughAction);
        return true;
    })) return false;
    output.swap(target);
    return true;
}
} // namespace magicstar::packet_adapters
