#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_PLAYER_REQUESTS_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_PLAYER_REQUESTS_H_

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001/P1001StartGameAdapter.h"
#include "MagicStar/PacketAdapters/P2168/P2168NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P2168/P2168Sound.h"
#include "MagicStar/PacketAdapters/P2225/P2225Collections.h"
#include "MagicStar/PacketAdapters/P2225/P2225CommandEditors.h"
#include "MagicStar/PacketAdapters/P2225/P2225DataStore.h"
#include "MagicStar/PacketAdapters/P2225/P2225Disconnect.h"
#include "MagicStar/PacketAdapters/P2225/P2225Item.h"
#include "MagicStar/PacketAdapters/P2225/P2225MovementRequests.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ValidateP2168ClientOptions(std::string_view body) {
  detail::P2225InventoryCursor cursor(body);
  if (cursor.boolean() && cursor.byte() > 3) return false;
  if (cursor.boolean()) cursor.boolean();
  return cursor.finished();
}

// This validates the common wire grammar, not permission to perform the action.
// The caller must bind the authenticated primary player and retain the original
// frame for the native handlers, including form, inventory and permission
// checks.
[[nodiscard]] inline bool ValidateP2168PlayerRequest(
    std::uint32_t packet_id, std::string_view body,
    std::uint64_t player_runtime_id) {
  // Local inspection budget, independent of native per-field gameplay limits.
  constexpr std::size_t kBodyBudget = 1024 * 1024;
  if (body.size() > kBodyBudget) return false;

  if (packet_id == 322) {  // ClientMovementPredictionSync
    detail::StartGameCursor prediction(body);
    // Both native versions write the same 131 flag bits, least significant
    // group first. The predicted actor can be the player's vehicle.
    for (unsigned group = 0; group < 19; ++group) {
      const auto bits = prediction.byte();
      if (group == 18 && bits > 0x1fU) return false;
      if ((bits & 0x80U) == 0) break;
    }
    for (unsigned field = 0; field < 12; ++field) prediction.finiteFloat();
    prediction.var64();
    prediction.boolean();
    return prediction.finished();
  }

  if (packet_id == 36) {  // PlayerAction
    const auto action = ReadP2225PlayerActionBody(body);
    return action && action->runtime_id == player_runtime_id && action->clientAction();
  }
  if (packet_id == 152) {  // EmoteList
    const auto emotes = ReadP2225EmoteList(body);
    return emotes && emotes->runtime_id == player_runtime_id;
  }
  if (packet_id == 75 || packet_id == 138) {
    std::size_t offset = 0;
    const auto runtime = wire::readVarUInt<std::uint64_t>(body, offset);
    if (!runtime || *runtime != player_runtime_id) return false;
    body.remove_prefix(offset);
  }
  if (packet_id == 68 || packet_id == 131) {
    std::size_t offset = 0;
    if (!wire::readVarUInt<std::uint64_t>(body, offset)) return false;
    if (packet_id == 131) {
      return wire::readVarUInt<std::uint64_t>(body, offset).has_value() &&
             offset == body.size();
    }
    body.remove_prefix(offset);
  }
  detail::P2225InventoryCursor cursor(body);
  bool supported = true;
  switch (packet_id) {
    case 34:  // BlockPickRequest
      cursor.signed32();
      cursor.signed32();
      cursor.signed32();
      cursor.boolean();
      cursor.byte();  // Native mMaxSlots is not a hotbar slot index.
      break;
    case 35:  // ActorPickRequest
      cursor.take(8);
      cursor.byte();
      cursor.boolean();
      break;
    case 48:  // PlayerHotbar; the native handler owns slot selection.
      cursor.var32();
      cursor.byte();
      cursor.boolean();
      break;
    case 60:  // SetDifficulty
      supported = cursor.var32() <= 3;
      break;
    case 62:   // SetPlayerGameType
    case 105:  // SetDefaultGameType
      supported = IsP2168DefaultGameType(cursor.signed32());
      break;
    case 64: {  // SimpleEvent
      const auto subtype = detail::ReadP2225ItemFixed16(cursor);
      supported = subtype >= 1 && subtype <= 3;
      break;
    }
    case 68: {  // MapInfoRequest; map IDs are independent of player identity.
      const auto count_bytes = cursor.take(4);
      if (!cursor.valid()) return false;
      const auto count = wire::little32(count_bytes);
      if (!cursor.countFits(count, 6)) return false;
      for (std::uint32_t i = 0; i < count; ++i) {
        cursor.take(4);
        // Both native readers reject indices outside the 128-by-128 map.
        if (detail::ReadP2225ItemFixed16(cursor) >= 16384) supported = false;
      }
      break;
    }
    case 75:  // ShowCredits; only the server can start the credits.
      supported = cursor.signed32() == 1;
      break;
    case 77: {  // CommandRequest
      const auto version = ReadP2225PlayerCommandVersion(body);
      return version && IsP2225KnownCommandVersion(*version);
    }
    case 78: {  // CommandBlockUpdate
      detail::PacketCursor edit(body);
      return detail::ReadCommandBlockUpdateFields(edit) && edit.finished();
    }
    case 90: {  // StructureBlockUpdate
      detail::PacketCursor edit(body);
      return detail::ReadStructureBlockUpdateFields(edit) && edit.finished();
    }
    case 97: {  // BookEdit
      cursor.signed32();
      switch (cursor.var32()) {
        case 0:
        case 1:
          cursor.signed32();
          cursor.slice();
          cursor.slice();
          break;
        case 2:
          cursor.signed32();
          break;
        case 3:
          cursor.signed32();
          cursor.signed32();
          break;
        case 4:
          cursor.slice();
          cursor.slice();
          cursor.slice();
          break;
        default:
          return false;
      }
      break;
    }
    case 98: {  // NpcRequest
      detail::StartGameCursor request(body);
      request.var64();  // The action targets an NPC, with its own runtime ID.
      if (request.byte() > 6) return false;
      request.string();
      request.byte();
      request.string();
      return request.finished();
    }
    case 101:  // ModalFormResponse; the two optionals are independent.
      cursor.var32();
      if (cursor.boolean()) cursor.slice();
      if (cursor.boolean()) supported = cursor.byte() <= 1;
      break;
    case 102:  // ServerSettingsRequest
      break;
    case 109: {  // LabTable
      constexpr std::uint8_t kStartCombine = 0;
      constexpr std::uint8_t kLastLabReaction = 12;
      if (cursor.byte() != kStartCombine) return false;
      cursor.signed32();
      cursor.signed32();
      cursor.signed32();
      supported = cursor.byte() <= kLastLabReaction;
      break;
    }
    case 123:  // LevelSoundEvent
      return InspectP2168CommonLevelSoundEvent(body) ==
             SoundConversionStatus::Converted;
    case 125:  // LecternUpdate
      cursor.take(2);  // Page and total pages. The backend owns the actual book.
      cursor.signed32();
      cursor.signed32();
      cursor.signed32();
      break;
    case 132: {  // StructureTemplateDataRequest
      constexpr std::uint32_t kMaxStructureNameBytes = 256;
      detail::StartGameCursor request(body);
      const auto name_bytes = request.var32();
      if (name_bytes > kMaxStructureNameBytes) return false;
      request.skip(name_bytes);
      request.vars(3);
      if (!detail::ReadP2225StructureSettings(request)) return false;
      const auto operation = request.byte();
      return request.finished() && operation <= 3;
    }
    case 138:  // Emote; identity is the bound runtime, not the opaque strings.
      cursor.slice();
      cursor.var32();
      cursor.slice();
      cursor.slice();
      supported = (cursor.byte() & ~0x03U) == 0;
      break;
    case 139: {  // MultiplayerSettings
      const auto action = cursor.signed32();
      supported = action >= 0 && action <= 2;
      break;
    }
    case 140:  // SettingsCommand
      cursor.slice();
      cursor.boolean();
      break;
    case 141:  // AnvilDamage
      cursor.signed32();
      cursor.signed32();
      cursor.signed32();
      break;
    case 154:  // PositionTrackingDBClientRequest; Query retains database ID
               // bits.
      supported = cursor.byte() == 0;
      cursor.signed32();
      break;
    case 171:  // CreatePhoto
      cursor.take(8);  // The native photo handler resolves the actor ID.
      cursor.slice();
      cursor.slice();
      break;
    case 178: {  // CodeBuilderSource
      const auto operation = cursor.byte();
      const auto category = cursor.byte();
      const auto code_status = cursor.byte();
      supported = operation <= 3 && category <= 2 && code_status <= 5;
      break;
    }
    case 184: {  // RequestAbility
      const auto ability = cursor.signed32();
      const auto type = cursor.byte();
      cursor.boolean();
      const auto value = cursor.take(4);
      if (value.size() != 4 ||
          (wire::little32(value) & 0x7f800000U) == 0x7f800000U) {
        return false;
      }
      supported = ability >= 0 && ability < 20 && (type == 1 || type == 2);
      break;
    }
    case 185: {  // RequestPermissions; the target can be another player.
      cursor.take(8);
      const auto level = cursor.signed32();
      cursor.byte();
      const auto reserved = cursor.byte();
      supported = level >= 0 && level <= 3 && reserved == 0;
      break;
    }
    case 306:  // PlayerToggleCrafterSlotRequest
      cursor.take(12);
      supported = cursor.byte() <= 8;
      cursor.boolean();
      break;
    case 329: {  // ServerboundPackSettingChange
      cursor.take(16);  // Pack UUID. The native handler resolves the pack.
      constexpr std::size_t kMaxSettingNameBytes = 128;
      if (cursor.slice().size() > kMaxSettingNameBytes) return false;
      switch (cursor.var32()) {
        case 0: {
          const auto number = cursor.take(4);
          if (!cursor.valid() ||
              (wire::little32(number) & 0x7f800000U) == 0x7f800000U) {
            return false;
          }
          break;
        }
        case 1:
          cursor.boolean();
          break;
        case 2:
          cursor.slice();
          break;
        default:
          return false;  // The string-list variant was added after 2168.
      }
      break;
    }
    case 332: {  // ServerboundDataStore
      return detail::ReadP2225DataStoreUpdate(cursor) && cursor.finished();
    }
    case 343: {  // ServerboundDataDrivenScreenClosed
      cursor.take(4);  // The native handler owns form IDs and close state.
      const auto reason = cursor.slice();
      supported = reason == "programmaticclose" ||
                  reason == "programmaticcloseall" ||
                  reason == "clientcanceled" || reason == "userbusy" ||
                  reason == "invalidform";
      break;
    }
    default:
      return false;
  }
  return cursor.finished() && supported;
}

[[nodiscard]] inline bool ValidateP2168PlayerServiceRequest(
    std::uint32_t packet_id, std::string_view body) {
  detail::P2225InventoryCursor cursor(body);
  switch (packet_id) {
    case 5:  // Disconnect
      return detail::ValidateNativeDisconnectBody(body, 147);
    case 92: {  // PurchaseReceipt
      constexpr std::uint32_t kMaxReceipts = 10000;
      const auto count = cursor.var32();
      if (count > kMaxReceipts) return false;
      for (std::uint32_t index = 0; index < count; ++index) {
        cursor.slice();  // BDS owns receipt validation.
        if (!cursor.valid()) return false;
      }
      break;
    }
    case 155: {  // DebugInfo
      detail::StartGameCursor debug(body);
      debug.var64();
      debug.string();
      return debug.finished();
    }
    case 342: {  // PartyChanged
      constexpr std::size_t kMaxPartyIdBytes = 49;
      if (cursor.boolean()) {
        if (cursor.slice().size() > kMaxPartyIdBytes) return false;
        cursor.boolean();
      }
      break;
    }
    case 350: {  // PartyDestinationCookieResponse
      constexpr std::size_t kMaxCookieBytes = 2048;
      if (cursor.slice().size() > kMaxCookieBytes) return false;
      cursor.boolean();
      break;
    }
    default:
      return false;
  }
  return cursor.finished();
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_PLAYER_REQUESTS_H_
