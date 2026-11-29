#pragma once

#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/Common/LegacyOptionalPackets.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerRequests.h"
#include "MagicStar/PacketAdapters/P2193/P2193EducationContent.h"
#include "MagicStar/PacketAdapters/P2193/P2193DebugPresentation.h"
#include "MagicStar/PacketAdapters/P2193/P2193GearContent.h"
#include "MagicStar/PacketAdapters/P2193/P2193PlayerAppearance.h"
#include "MagicStar/PacketAdapters/P2193/P2193Sound.h"
#include "MagicStar/PacketAdapters/P2193/P2193TrackingDiagnostics.h"
#include "MagicStar/PacketAdapters/P2168/P2168PositionTracking.h"

#include <cstdint>
#include <string_view>

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool IsP2193SharedPlayRequest(std::uint32_t id) {
    switch (id) {
    case 47:  // ContainerClose
    case 307: // SetPlayerInventoryOptions
    case 60:  // SetDifficulty
    case 62:  // SetPlayerGameType
    case 101: // ModalFormResponse
    case 102: // ServerSettingsRequest
    case 105: // SetDefaultGameType
    case 123: // LevelSoundEvent
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool IsP2193ContainerType(std::int8_t type) {
    return IsP2168ContainerType(type) || type == 37; // DataDrivenContainer
}

[[nodiscard]] inline bool ValidateP2193ContainerClose(std::string_view body) {
    return body.size() == 3 && IsP2193ContainerType(static_cast<std::int8_t>(body[1])) &&
           static_cast<std::uint8_t>(body[2]) <= 1;
}

[[nodiscard]] inline bool ValidateP2193SharedPlayRequest(std::uint32_t id, std::string_view body) {
    if (id == 47) return ValidateP2193ContainerClose(body);
    if (id == 307) return ValidateP2168InventoryOptions(body);
    if (id == 123) return ValidateP2193LevelSoundRequest(body);
    // The fixed codecs agree on these bodies. None embeds a player runtime ID.
    return IsP2193SharedPlayRequest(id) && ValidateP2168PlayerRequest(id, body, 0);
}

enum class P2193NotificationBody { Unrouted, Preserve, Validate };

[[nodiscard]] inline P2193NotificationBody P2193SharedPlayNotificationBody(std::uint32_t id) {
    switch (id) {
    case 190: // EditorNetwork
    case 28:  // MobEffect
    case 46:  // ContainerOpen
    case 47:  // ContainerClose
    case 62:  // SetPlayerGameType
    case 105: // SetDefaultGameType
    case 307: // SetPlayerInventoryOptions
    case 123: // LevelSoundEvent
    case 153: // PositionTrackingDBServerBroadcast
    case 326: // PlayerLocation
    case 151: // UpdatePlayerGameType
    case 181: // AgentActionEvent
    case 183: // LessonProgress
    case 74:  // BossEvent
    case 303: // OpenSign
    case 351: // SetPlayerFurnaceOptions
        return P2193NotificationBody::Validate;
    case 26:  // BlockEvent
    case 22:  // AddPainting
    case 38:  // HurtArmor
    case 96:  // SetLastHurtBy
    case 51:  // ContainerSetData
    case 133: // StructureTemplateDataResponse
    case 169: // NpcDialogue
    case 325: // PlayerUpdateEntityOverrides
    case 328: // PrimitiveShapes
    case 341: // LocatorBar
    case 118: // SpawnParticleEffect
    case 166: // AddVolumeEntity
    case 167: // RemoveVolumeEntity
    case 182: // ChangeMobProperty
    case 66:  // SpawnExperienceOrb
    case 88:  // SetTitle
    case 158: // AnimateEntity
    case 189: // DeathInfo
    case 85:  // Transfer
    case 91:  // ShowStoreOffer
    case 170: // EduUriResource
    case 177: // ScriptMessage
    case 192: // ServerStats
    case 309: // AwardAchievement
    case 346: // ServerStoreInfo
    case 347: // ServerPresenceInfo
    case 100: // ModalFormRequest
    case 103: // ServerSettingsResponse
    case 310: // ClientboundCloseForm
    case 106: // RemoveObjective
    case 107: // SetDisplayObjective
    case 108: // SetScore
    case 112: // SetScoreboardIdentity
    case 54:  // GuiDataPickItem
    case 104: // ShowProfile
    case 176: // PlayerStartItemCooldown
    case 179: // TickingAreasLoadStatus
    case 186: // ToastRequest
    case 159: // CameraShake
    case 138: // Emote
    case 152: // EmoteList
    case 308: // SetHud
    case 130: // OnScreenTextureAnimation
    case 168: // SimulationType
        return P2193NotificationBody::Preserve;
    default:
        return IsP2193EducationNotification(id) || IsP2193DebugPresentationNotification(id)
                   ? P2193NotificationBody::Validate
                   : P2193NotificationBody::Unrouted;
    }
}

[[nodiscard]] inline bool ValidateP2193SharedPlayNotification(std::uint32_t id, std::string_view body) {
    switch (id) {
    case 190:
        return ValidateLegacyEditorNetwork(body);
    case 28: {
        detail::PacketCursor cursor(body);
        cursor.var64(); // Actor runtime ID
        const auto operation = cursor.byte();
        const auto effect = cursor.signed32();
        cursor.var32(); // Amplifier
        cursor.boolean(); // Particles
        cursor.var32(); // Duration
        cursor.var64(); // Tick
        cursor.boolean(); // Ambient
        // Freezing was added in 26.60 and has no equivalent in 26.50.
        return cursor.finished() && operation >= 1 && operation <= 3 &&
               effect >= 1 && effect <= 37;
    }
    case 46: {
        detail::PacketCursor cursor(body);
        cursor.byte(); // Window ID
        const auto type = static_cast<std::int8_t>(cursor.byte());
        cursor.vars(3); // Block position
        cursor.var64(); // Actor unique ID
        return cursor.finished() && IsP2193ContainerType(type);
    }
    case 123:
        return ValidateP2193LevelSoundNotification(body);
    case 153:
        return ValidateP2168PositionTrackingBroadcast(body);
    case 326:
        return ValidateP2193PlayerLocation(body);
    case 164:
    case 331:
        return ValidateP2193DebugPresentationNotification(id, body);
    case 74:
        return InspectP2193BossEvent(body) == P2193BossEventKind::Notification;
    case 303:
        return ValidateP2193OpenSign(body);
    case 351:
        return ValidateP2193FurnaceOptions(body);
    case 151: {
        detail::PacketCursor cursor(body);
        const auto game_mode = cursor.signed32();
        cursor.var64(); // Player unique ID
        cursor.var64(); // Tick
        return cursor.finished() && IsP2168DefaultGameType(game_mode);
    }
    case 181: {
        detail::PacketCursor cursor(body);
        cursor.string(); // Agent request identifier
        const auto action = cursor.little32();
        cursor.string(); // Opaque native response
        return cursor.finished() && action >= 1 && action <= 18;
    }
    case 183: {
        detail::PacketCursor cursor(body);
        const auto action = cursor.signed32();
        cursor.var32(); // Score
        cursor.string();
        return cursor.finished() && action >= 0 && action <= 2;
    }
    case 47:
    case 62:
    case 105:
    case 307:
        return ValidateP2193SharedPlayRequest(id, body);
    default:
        return ValidateP2193EducationNotification(id, body);
    }
}

} // namespace magicstar::packet_adapters
