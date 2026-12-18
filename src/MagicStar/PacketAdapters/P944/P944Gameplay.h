#pragma once

#include "MagicStar/PacketAdapters/P944/P944Registry.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975LevelEvent.h"
#include "MagicStar/PacketAdapters/P975/P975Sound.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ProjectP2225ActorEventToP944(std::string_view body, std::string& output,
                                                       const P944ItemBinding* binding = nullptr, int protocol = 944) {
    return ProjectActorEvent(body, output, ActorEventPosition::Omitted, [binding](auto item) {
        return binding ? binding->TargetId(item) : std::nullopt;
    }, [protocol](std::uint8_t event, std::int32_t data) {
        // gophertunnel v1.51 adds WetnessStop, v1.53 KineticDamageDealt.
        // HurtWithoutReceivingDamage first appears with the 975 position field.
        const auto lastEvent = protocol < 859 ? 78 : protocol < 898 ? 79 : 80;
        return event <= lastEvent && p975_gameplay::actorEvent(event, data);
    });
}

[[nodiscard]] inline bool ProjectP2225PlaySoundToP944(std::string_view body, std::string& output) {
    detail::P2225PlaySoundView source;
    if (detail::ReadP2225PlaySound(body, source) != SoundConversionStatus::Converted) return false;
    std::string(source.prefix).swap(output);
    return true;
}

[[nodiscard]] constexpr unsigned LegacyLevelSoundLimit(int protocol) {
    if (protocol <= 819) {
        if (const auto* delta = detail::FindP121RegistryDelta(protocol)) return delta->soundIdLimit;
    }
    // The pinned PMMP tables report no changed indices within these prefixes.
    switch (protocol) {
        case 827: return 563;
        case 844: case 859: case 860: return 566;
        case 898: return 578;
        case 924: return 597;
        default: return 599;
    }
}

[[nodiscard]] inline std::optional<std::uint32_t> LegacyLevelSoundId(int protocol, std::uint32_t canonical) {
    if (protocol <= 819) {
        if (const auto* delta = detail::FindP121RegistryDelta(protocol)) {
            for (const auto& change : delta->changedSoundIds)
                if (change.baseId == canonical) return change.targetId;
            for (const auto& change : delta->changedSoundIds)
                if (change.targetId == canonical) return std::nullopt;
            if (std::ranges::binary_search(delta->removedSoundIds, canonical)) return std::nullopt;
        }
    }
    return canonical < LegacyLevelSoundLimit(protocol) ? std::optional(canonical) : std::nullopt;
}

[[nodiscard]] inline SoundConversionStatus ConvertLegacyLevelSoundToP2225(
    int protocol, std::string_view frame, std::string& output) {
    using Status = SoundConversionStatus;
    if (frame.size() >= kP2225SoundBodyBudget) return Status::TooLarge;
    std::size_t offset = 0;
    const auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    const auto idOffset = offset;
    const auto target = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (header != 123 || !target) return Status::Malformed;
    auto canonical = *target;
    if (protocol <= 819) {
        if (const auto* delta = detail::FindP121RegistryDelta(protocol)) {
            for (const auto& change : delta->changedSoundIds)
                if (change.targetId == *target) canonical = change.baseId;
        }
    }
    if (LegacyLevelSoundId(protocol, canonical) != target) return Status::Unsupported;
    // Check the old layout before padding can complete a spurious FireAtPosition.
    detail::PacketCursor payload(frame.substr(offset));
    payload.skip(12);
    payload.var32();
    payload.string();
    payload.skip(protocol <= 776 ? 2 : 10);
    if (!payload.finished()) return Status::Malformed;
    std::string framed(frame.substr(0, idOffset));
    wire::appendVarUInt32(framed, canonical);
    framed.append(frame.substr(offset));
    if (protocol <= 776) framed.append(8, '\0'); // This layout has no entity ID.
    framed.push_back('\0'); // No FireAtPosition on these protocols.
    return ConvertP975LevelSoundEventFrameToP2225(framed, output, SelectLegacyBlockProjector(protocol));
}

template <Legacy924Or944 Target = Legacy924Or944::P944>
[[nodiscard]] inline bool ProjectP2225LevelSoundToP944(
    std::string_view body, std::string& output, int protocol = Target == Legacy924Or944::P924 ? 924 : 944) {
    detail::P2225LevelSoundEventView source;
    if (detail::ReadP2225LevelSoundEvent(body, source) != SoundConversionStatus::Converted) return false;
    const auto canonical = p975_sound::find(source.sound_name);
    const auto id = canonical ? LegacyLevelSoundId(protocol, *canonical) : std::nullopt;
    if (!id) return false;
    detail::P2225InventoryCursor cursor(body);
    (void)cursor.slice();
    auto position = cursor.take(12);
    (void)cursor.signed32();
    const auto tail = cursor.offset();
    const auto extra = p975_sound::projectExtra(source, protocol, SelectLegacyBlockProjector(protocol));
    if (!extra) return false;
    cursor.slice();
    cursor.boolean();
    cursor.boolean();
    if (protocol > 776) cursor.take(8);
    const auto commonEnd = cursor.offset();
    if (!cursor.valid()) return false;
    std::string target;
    wire::appendVarUInt32(target, *id);
    target.append(position);
    p975_sound::appendSigned(target, *extra);
    // 786 adds the actor unique ID; this family predates FireAtPosition.
    target.append(body.substr(tail, commonEnd - tail));
    target.swap(output);
    return true;
}

} // namespace magicstar::packet_adapters
