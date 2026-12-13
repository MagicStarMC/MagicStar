#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include <string>
#include <vector>

namespace magicstar::packet_adapters {

// 2225 selects an action per entry. Earlier clients use one action per packet.
// Keep adjacent runs in order so removing and re-adding the same ID stays observable.
[[nodiscard]] inline bool ProjectLegacyScores(std::string_view body, std::vector<std::string>& output) {
    if (body.size() > 8 * 1024 * 1024) return false;
    detail::PacketCursor cursor(body);
    const auto count = cursor.var32();
    if (count > 65535) return false;
    std::vector<std::string> packets;
    std::string entries;
    unsigned run = 0;
    char action = 0;
    const auto flush = [&] {
        auto& packet = packets.emplace_back(1, action);
        wire::appendVarUInt32(packet, run);
        packet += entries;
        entries.clear();
        run = 0;
    };
    constexpr std::string_view names[]{"remove", "changeplayer", "changeentity", "changefakeplayer"};
    for (unsigned i = 0; i < count; ++i) {
        const auto variant = cursor.var32();
        if (variant > 3 || cursor.readString() != names[variant]) return false;
        const char next = variant == 0 ? 1 : 0;
        if (run && action != next) flush();
        action = next;
        const auto begin = cursor.offset();
        cursor.var64();
        if (variant == 0) {
            entries.append(body.substr(begin, cursor.offset() - begin));
            const auto objective = cursor.boolean() ? cursor.readString() : std::string_view{};
            wire::appendVarUInt32(entries, static_cast<std::uint32_t>(objective.size()));
            entries.append(objective);
            entries.append(4, '\0');
        } else {
            cursor.string();
            cursor.skip(4);
            entries.append(body.substr(begin, cursor.offset() - begin));
            entries.push_back(static_cast<char>(variant));
            const auto identity = cursor.offset();
            if (variant == 3) cursor.string();
            else cursor.var64();
            entries.append(body.substr(identity, cursor.offset() - identity));
        }
        if (!cursor.valid()) return false;
        ++run;
    }
    if (!cursor.finished()) return false;
    if (run) flush();
    output.swap(packets);
    return true;
}

[[nodiscard]] inline bool ProjectLegacyScoreIdentities(std::string_view body, std::string& output) {
    detail::PacketCursor cursor(body);
    const auto action = cursor.byte();
    const auto count = cursor.var32();
    if (action > 1 || count > 65535) return false;
    std::string converted(body.substr(0, cursor.offset()));
    for (unsigned i = 0; i < count; ++i) {
        const auto begin = cursor.offset();
        cursor.var64();
        converted.append(body.substr(begin, cursor.offset() - begin));
        const auto present = cursor.boolean();
        if (action == 0 && !present) return false;
        if (present) {
            const auto identity = cursor.offset();
            cursor.var64();
            if (action == 0) converted.append(body.substr(identity, cursor.offset() - identity));
        }
        if (!cursor.valid()) return false;
    }
    if (!cursor.finished()) return false;
    output.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
