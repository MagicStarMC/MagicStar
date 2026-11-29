#pragma once

#include "MagicStar/PacketAdapters/P944/P944Registry.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975LevelEvent.h"
#include "MagicStar/PacketAdapters/P975/P975Sound.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ProjectP2225ActorEventToP944(std::string_view body, std::string& output,
                                                       const P944ItemBinding* binding = nullptr) {
    return ProjectActorEvent(body, output, ActorEventPosition::Omitted, [binding](auto item) {
        return binding ? binding->TargetId(item) : std::nullopt;
    }, p975_gameplay::actorEvent);
}

[[nodiscard]] inline bool ProjectP2225PlaySoundToP944(std::string_view body, std::string& output) {
    detail::P2225PlaySoundView source;
    if (detail::ReadP2225PlaySound(body, source) != SoundConversionStatus::Converted) return false;
    std::string(source.prefix).swap(output);
    return true;
}

template <Legacy924Or944 Target = Legacy924Or944::P944>
[[nodiscard]] inline bool ProjectP2225LevelSoundToP944(std::string_view body, std::string& output) {
    detail::P2225LevelSoundEventView source;
    if (detail::ReadP2225LevelSoundEvent(body, source) != SoundConversionStatus::Converted) return false;
    auto id = p975_sound::find(source.sound_name);
    if (!id || *id >= (Target == Legacy924Or944::P924 ? 597U : 599U)) return false;
    detail::P2225InventoryCursor cursor(body);
    (void)cursor.slice();
    auto position = cursor.take(12);
    (void)cursor.signed32();
    const auto tail = cursor.offset();
    auto extra = std::bit_cast<std::uint32_t>(source.extra_data);
    if (p975_sound::blockSound(source.sound_name) && source.extra_data != -1) {
        auto projected = Target == Legacy924Or944::P924 ? ProjectP2225BlockToP924(extra) : ProjectP2225BlockToP944(extra);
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
