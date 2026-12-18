#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2168/Data/P2168SoundCatalog.h"
#include "MagicStar/PacketAdapters/P2193/P2193BlockProjection.h"
#include "MagicStar/PacketAdapters/P2225/P2225SoundReader.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace magicstar::packet_adapters {

struct P2193SoundUpdate {
    std::uint64_t handle;
    std::uint32_t type;

    [[nodiscard]] bool stopsPlayback() const { return type == 0; }
};

[[nodiscard]] inline SoundConversionStatus InspectP2193PlaySound(
    std::string_view body, std::optional<std::uint64_t>& handle) {
    detail::P2225PlaySoundView sound;
    const auto status = detail::ReadP2225PlaySound(body, sound);
    if (status != SoundConversionStatus::Converted) return status;
    // The two protocols preserve both optional fields, so callers can send the original body.
    if (sound.handle.size() == 1) {
        handle.reset();
    } else {
        handle = detail::PacketCursor(sound.handle.substr(1)).little64();
    }
    return status;
}

[[nodiscard]] inline SoundConversionStatus ConvertP2225SoundUpdateToP2193(
    std::string_view body, std::string& output, P2193SoundUpdate& update) {
    detail::P2225SoundUpdateView sound;
    const auto status = detail::ReadP2225SoundUpdate(body, sound);
    if (status != SoundConversionStatus::Converted) return status;

    std::string converted(sound.handle);
    // The native older writer repeats the event in all seven union slots. This supplies both
    // the final slot and the matching field in decoders that retain slots by name.
    for (unsigned slot = 0; slot < 7; ++slot) {
        converted.append(sound.event_type);
        converted.append(sound.parameters);
    }
    update = {detail::PacketCursor(sound.handle).little64(), sound.type};
    output.swap(converted);
    return status;
}

[[nodiscard]] inline SoundConversionStatus InspectP2193RecordStarted(
    std::string_view body, std::uint64_t& handle) {
    return detail::ReadP2225RecordStarted(body, handle);
}

[[nodiscard]] inline bool ValidateP2193LevelSoundRequest(std::string_view body) {
    detail::P2225LevelSoundEventView sound;
    if (detail::ReadP2225LevelSoundEvent(body, sound) != SoundConversionStatus::Converted)
        return false;
    if (!detail::IsUnboundPlayerSound(sound)) return false;
    if (sound.extra_data != -1 && sound.extra_data != 0)
        return detail::IsSharedBlockSound(sound, ProjectP2225BlockNetworkIdToP2193);
    // A client may emit only the verified unbound advisory sound family.
    const auto name = sound.sound_name;
    return name == "attack.nodamage" || name == "fall" || name == "jump" ||
           name == "place" || name == "splash" || name == "step";
}

[[nodiscard]] inline bool ReadP2193LevelSoundNotification(
    std::string_view body, detail::P2225LevelSoundEventView& sound) {
    if (detail::ReadP2225LevelSoundEvent(body, sound) != SoundConversionStatus::Converted)
        return false;
    return sound.sound_name != "undefined" && sound.sound_name != "step_sand" &&
           sound.sound_name != "dash_ready" && detail::IsP2168CommonSoundName(sound.sound_name);
}

[[nodiscard]] inline bool ValidateP2193LevelSoundNotification(std::string_view body) {
    detail::P2225LevelSoundEventView sound;
    return ReadP2193LevelSoundNotification(body, sound) && detail::CanPreserveLegacyLevelSoundExtra(sound);
}

[[nodiscard]] inline bool PrepareP2193LevelSoundNotification(std::string& body) {
    detail::P2225LevelSoundEventView sound;
    if (!ReadP2193LevelSoundNotification(body, sound)) return false;
    if (detail::CanPreserveLegacyLevelSoundExtra(sound)) return true;
    return detail::IsBlockSound(sound.sound_name) &&
           detail::ProjectLevelSoundBlockId(body, sound, body, ProjectP2225BlockNetworkIdToP2193);
}

enum class P2193SoundAction { Play, Update, StopHandle, Record, StopNamed, StopAll };

struct P2193SoundPacket {
    P2193SoundAction action;
    std::optional<std::uint64_t> handle;
    std::string name;
    std::string body;
};

[[nodiscard]] inline std::optional<P2193SoundPacket>
PrepareP2193SoundPacket(std::uint32_t id, std::string body) {
    if (body.size() > kP2225SoundBodyBudget) return std::nullopt;
    switch (id) {
    case 86: {
        std::optional<std::uint64_t> handle;
        if (InspectP2193PlaySound(body, handle) != SoundConversionStatus::Converted) return std::nullopt;
        std::string name;
        if (handle) name = detail::PacketCursor(body).readString();
        return P2193SoundPacket{P2193SoundAction::Play, handle, std::move(name), std::move(body)};
    }
    case 87: {
        detail::PacketCursor cursor(body);
        const auto name = cursor.readString();
        const auto stop_all = cursor.boolean();
        cursor.boolean(); // Legacy music option remains in the native body.
        if (!cursor.finished()) return std::nullopt;
        return P2193SoundPacket{stop_all ? P2193SoundAction::StopAll : P2193SoundAction::StopNamed,
                                std::nullopt, std::string(name), std::move(body)};
    }
    case 348: {
        P2193SoundUpdate update;
        std::string target;
        if (ConvertP2225SoundUpdateToP2193(body, target, update) != SoundConversionStatus::Converted)
            return std::nullopt;
        return P2193SoundPacket{update.stopsPlayback() ? P2193SoundAction::StopHandle : P2193SoundAction::Update,
                                update.handle, {}, std::move(target)};
    }
    case 352: {
        std::uint64_t handle;
        if (InspectP2193RecordStarted(body, handle) != SoundConversionStatus::Converted) return std::nullopt;
        return P2193SoundPacket{P2193SoundAction::Record, handle, {}, std::move(body)};
    }
    default:
        return std::nullopt;
    }
}

} // namespace magicstar::packet_adapters
