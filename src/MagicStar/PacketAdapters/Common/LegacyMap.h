#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include <array>
#include <string>

namespace magicstar::packet_adapters {

// Modern maps have independent optionals. Legacy maps group them by flag.
[[nodiscard]] inline bool ProjectLegacyMap(int protocol, std::string_view body, std::string& output) {
    if (body.size() > 8 * 1024 * 1024) return false;
    detail::PacketCursor c(body);
    c.var64();
    const auto flagsAt = c.offset();
    c.byte();
    c.boolean();
    c.vars(3);
    if (!c.valid()) return false;
    std::string map(body.substr(0, c.offset()));
    map.insert(flagsAt, 1, '\0');
    const auto copy = [&](std::size_t begin) { map.append(body.substr(begin, c.offset() - begin)); };
    const auto colour = [&] {
        // BEARGB is B,G,R,A on the wire. VarRGBA packs R into the low byte.
        const auto bgra = c.little32();
        wire::appendVarUInt32(map, (bgra & 0xff00ff00U) | ((bgra & 255U) << 16) | ((bgra >> 16) & 255U));
    };
    if (c.boolean()) {
        map[flagsAt] |= 8;
        const auto begin = c.offset();
        const auto count = c.count(c.var32(), 1);
        for (unsigned i = 0; i < count && c.valid(); ++i) c.var64();
        copy(begin);
    }
    const auto hasScale = c.boolean();
    if (hasScale) map.push_back(static_cast<char>(c.byte()));
    const auto objects = c.boolean();
    std::string tracked;
    if (objects) {
        const auto count = c.count(c.var32(), 6);
        wire::appendVarUInt32(tracked, count);
        for (unsigned i = 0; i < count && c.valid(); ++i) {
            const auto type = c.little32();
            if (type > 1 || c.boolean() != (type == 0)) return false;
            tracked.push_back(static_cast<char>(type));
            tracked.append(3, '\0');
            if (type == 0) {
                const auto begin = c.offset();
                c.var64();
                tracked.append(body.substr(begin, c.offset() - begin));
            }
            if (c.boolean() != (type == 1)) return false;
            if (type == 1) {
                wire::appendVarUInt32(tracked, c.var32());
                const auto y = c.var32();
                wire::appendVarUInt32(tracked, protocol < 944 ? (y >> 1) ^ (0U - (y & 1U)) : y);
                wire::appendVarUInt32(tracked, c.var32());
            }
        }
    }
    const auto decorations = c.boolean();
    if (objects || decorations) {
        map[flagsAt] |= 4;
        if (objects) map += tracked;
        else map.push_back(0);
        const auto count = decorations ? c.count(c.var32(), 9) : 0U;
        wire::appendVarUInt32(map, count);
        for (unsigned i = 0; i < count && c.valid(); ++i) {
            const auto marker = c.byte();
            if (marker > 29) return false;
            map.push_back(static_cast<char>(marker >= 25 ? 7 : marker));
            const auto begin = c.offset();
            c.skip(3);
            c.string();
            copy(begin);
            colour();
        }
    }
    const bool texture = c.boolean();
    std::array<std::uint32_t, 4> rect{};
    for (unsigned i = 0; i < rect.size(); ++i) {
        if (i && c.boolean() != texture) return false;
        if (texture) {
            const auto value = c.signed32();
            if (!c.valid() || value < 0 || value > 128) return false;
            rect[i] = static_cast<std::uint32_t>(value);
            wire::appendVarUInt32(map, rect[i] << 1);
        }
    }
    if (c.boolean() != texture) return false;
    if (texture) {
        map[flagsAt] |= 2;
        const auto count = c.count(c.var32(), 4);
        const auto [width, height, x, y] = rect;
        if (x + width > 128 || y + height > 128 || count != width * height) return false;
        wire::appendVarUInt32(map, count);
        map.reserve(map.size() + 5U * count);
        for (unsigned i = 0; i < count; ++i) colour();
    }
    if (!c.finished() || hasScale != (map[flagsAt] != 0)) return false;
    output.swap(map);
    return true;
}

} // namespace magicstar::packet_adapters
