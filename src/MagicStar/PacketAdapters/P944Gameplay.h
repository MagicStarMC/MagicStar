#pragma once

#include "MagicStar/PacketAdapters/P944Registry.h"
#include "MagicStar/PacketAdapters/P975Gameplay.h"
#include "MagicStar/PacketAdapters/P975LevelEvent.h"
#include "MagicStar/PacketAdapters/P975Sound.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ProjectP2225ActorEventToP944(std::string_view body, std::string& output) {
    if (!ValidateP975NativeGameplayBody(27, body)) return false;
    detail::StartGameCursor cursor(body);
    cursor.var64();
    cursor.byte();
    cursor.signed32();
    if (cursor.boolean() || !cursor.finished()) return false;
    std::string(body.substr(0, body.size() - 1)).swap(output);
    return true;
}

[[nodiscard]] inline bool ProjectP2225PlaySoundToP944(std::string_view body, std::string& output) {
    detail::P2225PlaySoundView source;
    if (detail::ReadP2225PlaySound(body, source) != SoundConversionStatus::Converted) return false;
    std::string(source.prefix).swap(output);
    return true;
}

[[nodiscard]] inline bool ProjectP2225LevelSoundToP944(std::string_view body, std::string& output) {
    detail::P2225LevelSoundEventView source;
    if (detail::ReadP2225LevelSoundEvent(body, source) != SoundConversionStatus::Converted) return false;
    auto id = p975_sound::find(source.sound_name);
    if (!id || *id >= 599) return false; // PushedByPlayer and Bounce were appended in 975.
    detail::P2225InventoryCursor cursor(body);
    (void)cursor.slice();
    auto position = cursor.take(12);
    (void)cursor.signed32();
    const auto tail = cursor.offset();
    auto extra = std::bit_cast<std::uint32_t>(source.extra_data);
    if (p975_sound::blockSound(source.sound_name) && source.extra_data != -1) {
        auto projected = ProjectP2225BlockToP944(extra);
        if (!projected) return false;
        extra = *projected;
    } else if (source.sound_name != "splash" && source.extra_data != -1 && source.extra_data != 0) {
        return false;
    }
    cursor.slice();
    cursor.boolean();
    cursor.boolean();
    cursor.take(8);
    const auto commonEnd = cursor.offset();
    if (!cursor.valid()) return false;
    std::string target;
    wire::appendVarUInt32(target, *id);
    target.append(position);
    p975_sound::appendSigned(target, extra);
    // 944 ends with the actor unique ID; only 975 has FireAtPosition.
    target.append(body.substr(tail, commonEnd - tail));
    target.swap(output);
    return true;
}

} // namespace magicstar::packet_adapters
