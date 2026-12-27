#pragma once

#include <optional>
#include "MagicStar/PacketAdapters/P2168/P2168PlayerRequests.h"
#include "MagicStar/PacketAdapters/P944/P944Gameplay.h"

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool IsP685AdditionalRequest(std::uint32_t id) {
    switch (id) {
    case 24: case 78: case 90: case 92: case 120: case 132: case 155: case 156: case 171: case 194:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] inline bool P685RequestNamesPlayer(
    std::uint32_t id, std::string_view body, std::optional<std::int64_t> player) {
    if (!player || *player == -1) return false;
    detail::PacketCursor cursor(body);
    if (id == 155) return cursor.signed64() == *player && cursor.valid();
    return id == 171 && cursor.little64() == static_cast<std::uint64_t>(*player) && cursor.valid();
}

[[nodiscard]] inline std::optional<std::uint32_t> ReadP685Violation(std::string_view body) {
    detail::PacketCursor cursor(body);
    const auto type = cursor.signed32();
    const auto severity = cursor.signed32();
    const auto packet = cursor.signed32();
    cursor.string();
    if (!cursor.finished() || type < -1 || type > 0 || severity < -1 || severity > 2 ||
        packet < 0 || packet > 1023) return std::nullopt;
    return static_cast<std::uint32_t>(packet);
}

[[nodiscard]] inline bool ConvertP685EditorRequest(
    std::uint32_t id, std::string_view body, std::string& output) {
    if (body.size() > 1024 * 1024) return false;
    detail::PacketCursor cursor(body);
    std::string target;
    std::size_t copied = 0;
    const auto copy = [&] {
        target.append(body.substr(copied, cursor.offset() - copied));
        copied = cursor.offset();
    };
    const auto position = [&] {
        cursor.var32();
        copy();
        const auto y = cursor.var32();
        wire::appendVarUInt32(target, (y << 1) ^ (0U - (y >> 31)));
        copied = cursor.offset();
        cursor.var32();
    };
    if (id == 78) {
        if (cursor.boolean()) {
            position();
            cursor.var32();
            cursor.booleans(2);
        } else if (!cursor.var64()) return false;
        cursor.string();
        cursor.string();
        cursor.string();
        copy();
        target.push_back('\0'); // No filtered display name in v685.
        cursor.boolean();
        cursor.skip(4);
        cursor.boolean();
    } else if (id == 90 || id == 132) {
        if (id == 90) {
            position();
            cursor.string();
            copy();
            target.push_back('\0'); // Absent optional filtered structure name.
            cursor.string();
            cursor.booleans(2);
            cursor.var32();
        } else {
            cursor.string();
            position();
        }
        cursor.string();
        cursor.booleans(3);
        position(); // Size and offset also used unsigned Y, including negative offsets.
        position();
        cursor.var64();
        cursor.skip(3 + 8 + 4 + 12);
        if (id == 90) {
            copy();
            const auto mode = cursor.signed32();
            if (mode < 0 || mode > 1) return false;
            target.push_back(static_cast<char>(mode));
            copied = cursor.offset();
            cursor.booleans(2);
        } else cursor.byte();
    } else return false;
    if (!cursor.finished()) return false;
    copy();
    if (!ValidateP2168PlayerRequest(id, target, 0)) return false;
    output.swap(target);
    return true;
}

[[nodiscard]] inline bool ConvertP685SoundRequest(
    std::uint32_t id, std::string_view body, std::string& output) {
    if ((id != 24 && id != 120) || body.size() >= kP2225SoundBodyBudget) return false;
    detail::PacketCursor cursor(body);
    const auto sound = cursor.byte();
    for (int axis = 0; axis < 3; ++axis) cursor.finiteFloat();
    cursor.signed32();
    const auto extraEnd = cursor.offset();
    std::string_view actor;
    if (id == 24) {
        // Mojang 685 LevelSoundEventPacketV1 uses ActorType, not a string.
        switch (cursor.signed32()) {
        case 0: case 1: break;
        case 319: actor = "minecraft:player"; break;
        default: return false;
        }
    } else actor = cursor.readString();
    const auto flags = cursor.offset();
    cursor.booleans(2);
    if (!cursor.finished()) return false;
    std::string frame(1, '\x7b');
    wire::appendVarUInt32(frame, sound);
    frame.append(body.substr(1, extraEnd - 1));
    wire::appendVarUInt32(frame, static_cast<std::uint32_t>(actor.size()));
    frame.append(actor);
    frame.append(body.substr(flags));
    return ConvertLegacyLevelSoundToP2225(685, frame, output) == SoundConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters
