#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_NATIVE_BOOTSTRAP_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_NATIVE_BOOTSTRAP_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P2168/P2168ItemBinding.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ProjectP2225DisconnectReasonToP2168(
    std::string_view body, std::string& target) {
  std::size_t offset = 0;
  const auto reason = wire::readVarUInt<std::uint32_t>(body, offset);
  constexpr std::uint32_t kFirstNewReason = 148;
  constexpr std::uint32_t kLastNewReason = 150;
  if (!reason || (*reason & 1U) != 0 || (*reason >> 1) < kFirstNewReason ||
      (*reason >> 1) > kLastNewReason || offset == body.size()) {
    return false;
  }
  // Unknown is shared by both versions. The native message variant follows.
  std::string projected(1, '\0');
  projected.append(body.substr(offset));
  target.swap(projected);
  return true;
}

[[nodiscard]] inline bool IsP2168DefaultGameType(std::int32_t type) {
  return (type >= 0 && type <= 2) || type == 5 || type == 6;
}

[[nodiscard]] inline bool IsP2168CommandOutput(std::uint8_t origin,
                                               std::int32_t output_type) {
  return (origin == 0 || origin == 3 || origin == 4) && output_type >= 0 &&
         output_type <= 4;
}

[[nodiscard]] inline bool IsP2168CompletedItemUse(
    std::int16_t item_id, std::int32_t method,
    const P2168ItemBinding& binding) {
  // The advertised registry deliberately retains source numeric item IDs.
  return method >= -1 && method <= 16 &&
         (item_id == 0 || binding.FindName(item_id).has_value());
}

enum class P2168ActorEventDisposition { Forward, OmitWhenSpawned, Unsupported };

[[nodiscard]] inline P2168ActorEventDisposition ClassifyP2168ActorEvent(
    std::uint8_t event, std::int32_t event_data,
    const P2168ItemBinding* binding = nullptr) {
  using Disposition = P2168ActorEventDisposition;
  constexpr std::uint8_t kHurt = 2;
  constexpr std::uint8_t kShake = 39;
  constexpr std::uint8_t kFeed = 57;
  constexpr std::uint8_t kLeashDestroyed = 63;
  constexpr std::uint8_t kCaravanUpdated = 64;
  if (event == kFeed && event_data != 0) {
    const auto packed = static_cast<std::uint32_t>(event_data);
    if (!binding) return Disposition::Unsupported;
    // Feed packs the signed item ID above the aux value. The advertised
    // registry retains source IDs; nonzero aux semantics remain unverified.
    const auto high = static_cast<std::int32_t>(packed >> 16);
    const auto item_id = high < 0x8000 ? high : high - 0x10000;
    return (packed & 0xffffu) == 0 && binding->FindName(item_id).has_value()
               ? Disposition::Forward
               : Disposition::OmitWhenSpawned;
  }
  // Hurt carries native damage data. For the other events a shared enum is
  // not enough: preserve only the nonzero payloads replayed on both versions.
  if (event == kHurt || (event == kShake && event_data == 7) ||
      (event == kLeashDestroyed && event_data == 1) ||
      (event == kCaravanUpdated && event_data == 2) ||
      (event_data == 0 &&
       (event <= 8 || (event >= 10 && event <= 39) || event == kFeed ||
        (event >= 60 && event <= 74) || (event >= 76 && event <= 81)))) {
    return Disposition::Forward;
  }
  if (event == kShake || event == kLeashDestroyed || event == kCaravanUpdated) {
    return Disposition::OmitWhenSpawned;
  }
  return Disposition::Unsupported;
}

[[nodiscard]] inline bool IsP2168ActorEvent(
    std::uint8_t event, std::int32_t event_data,
    const P2168ItemBinding* binding = nullptr) {
  return ClassifyP2168ActorEvent(event, event_data, binding) ==
         P2168ActorEventDisposition::Forward;
}

// These fixed 2225-to-2168 S2C schemas retain the native serializer. The caller
// must supply a trusted in-process Packet and enforce connection ownership;
// an ID alone does not validate bytes received from a peer.
[[nodiscard]] inline bool IsP2168NativeBootstrapPacket(
    std::uint32_t packet_id) {
  switch (packet_id) {
    case 3:    // ServerToClientHandshake
    case 9:    // Text
    case 10:   // SetTime
    case 14:   // RemoveActor
    case 16:   // ServerPlayerPostMovePosition (debug draw)
    case 17:   // TakeItemActor
    case 18:   // MoveActorAbsolute
    case 22:   // AddPainting
    case 26:   // BlockEvent
    case 27:   // ActorEvent (guarded by its typed data policy)
    case 28:   // MobEffect
    case 29:   // UpdateAttributes
    case 36:   // PlayerAction (ChangeDimensionAck)
    case 38:   // HurtArmor (both native versions use unsigned slot masks)
    case 40:   // SetActorMotion
    case 41:   // SetActorLink
    case 42:   // SetHealth
    case 43:   // SetSpawnPosition
    case 45:   // Respawn
    case 48:   // PlayerHotBar
    case 51:   // ContainerSetData
    case 54:   // GuiDataPickItem
    case 59:   // SetCommandsEnabled
    case 60:   // SetDifficulty
    case 61:   // ChangeDimension
    case 62:   // SetPlayerGameType
    case 64:   // SimpleEvent
    case 66:   // SpawnExperienceOrb
    case 70:   // ChunkRadiusUpdated
    case 72:   // GameRulesChanged
    case 73:   // Camera
    case 75:   // ShowCredits
    case 79:   // CommandOutput (guarded by its typed origin/type policy)
    case 85:   // Transfer, including the optional gathering
    case 87:   // StopSound
    case 88:   // SetTitle
    case 89:   // AddBehaviorTree
    case 91:   // ShowStoreOffer (guarded by its target redirect type)
    case 95:   // AutomationClientConnect
    case 96:   // SetLastHurtBy (guarded by the typed actor policy)
    case 99:   // PhotoTransfer
    case 100:  // ModalFormRequest
    case 103:  // ServerSettingsResponse
    case 104:  // ShowProfile
    case 105:  // SetDefaultGameType (guarded by its typed game-type policy)
    case 106:  // RemoveObjective
    case 107:  // SetDisplayObjective
    case 108:  // SetScore (native writer normalizes empty remove objectives)
    case 109:  // LabTable
    case 112:  // SetScoreboardIdentity
    case 114:  // UpdateSoftEnum
    case 115:  // NetworkStackLatency
    case 118:  // SpawnParticleEffect (native optional Molang variables)
    case 119:  // AvailableActorIdentifiers
    case 121:  // NetworkChunkPublisherUpdate
    case 122:  // BiomeDefinitionList
    case 130:  // OnScreenTextureAnimation
    case 133:  // StructureTemplateDataResponse (native compound and response type)
    case 137:  // EducationSettings
    case 138:  // Emote
    case 139:  // MultiplayerSettings
    case 142:  // CompletedUsingItem (guarded by the advertised item binding)
    case 146:  // PlayerEnchantOptions (server recipe IDs remain unchanged)
    case 149:  // PlayerArmorDamage
    case 150:  // CodeBuilder
    case 151:  // UpdatePlayerGameType
    case 152:  // EmoteList
    case 155:  // DebugInfo
    case 157:  // MotionPredictionHints
    case 158:  // AnimateEntity
    case 159:  // CameraShake
    case 160:  // PlayerFog
    case 161:  // CorrectPlayerMovePrediction
    case 164:  // ClientboundDebugRenderer
    case 165:  // SyncActorProperty
    case 166:  // AddVolumeEntity
    case 167:  // RemoveVolumeEntity
    case 168:  // SimulationType
    case 169:  // NpcDialogue
    case 170:  // EduUriResource
    case 176:  // PlayerStartItemCooldown
    case 177:  // ScriptMessage
    case 179:  // TickingAreasLoadStatus
    case 181:  // AgentActionEvent
    case 182:  // ChangeMobProperty
    case 183:  // LessonProgress
    case 186:  // ToastRequest
    case 188:  // UpdateAdventureSettings
    case 189:  // DeathInfo
    case 191:  // FeatureRegistry (server-owned names and binary JSON)
    case 192:  // ServerStats
    case 195:  // GameTestResults
    case 196:  // UpdateClientInputLocks (preserve the complete packed field)
    case 300:  // CameraInstruction (both native versions use plain spline
               // fields)
    case 302:  // TrimData
    case 303:  // OpenSign
    case 304:  // AgentAnimation (guarded by its target animation type)
    case 307:  // SetPlayerInventoryOptions
    case 308:  // SetHud
    case 309:  // AwardAchievement
    case 310:  // ClientboundCloseForm
    case 313:  // JigsawStructureData
    case 314:  // CurrentStructureFeature
    case 316:  // CameraAimAssist
    case 317:  // ContainerRegistryCleanup (guarded by target container names)
    case 318:  // MovementEffect (guarded by the shared effect enum)
    case 320:  // CameraAimAssistPresets
    case 325:  // PlayerUpdateEntityOverrides
    case 326:  // PlayerLocation (guarded by the location variant)
    case 327:  // ClientboundControlSchemeSet (guarded by the target schemes)
    case 330:  // ClientboundDataStore (guarded by the update count)
    case 331:  // GraphicsOverrideParameter
    case 333:  // ClientboundDataDrivenUIShowScreen (guarded by screen ID length)
    case 334:  // ClientboundDataDrivenUICloseScreen
    case 335:  // ClientboundDataDrivenUIReload
    case 336:  // ClientboundTextureShift (guarded by the shared action enum)
    case 339:  // CameraAimAssistActorPriority
    case 337:  // VoxelShapes
    case 341:  // LocatorBar (guarded by the waypoint action and count)
    case 344:  // SyncWorldClocks
    case 346:  // ServerStoreInfo
    case 347:  // ServerPresenceInfo
    case 349:  // SendPartyDestinationCookie
      return true;
    default:
      return false;
  }
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_NATIVE_BOOTSTRAP_H_
