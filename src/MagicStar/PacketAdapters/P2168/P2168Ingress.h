#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_INGRESS_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_INGRESS_H_

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/Common/LegacyOptionalPackets.h"
#include "MagicStar/PacketAdapters/P2168/P2168Actor.h"
#include "MagicStar/PacketAdapters/P2168/P2168BlockActorData.h"
#include "MagicStar/PacketAdapters/P2168/P2168BossEvent.h"
#include "MagicStar/PacketAdapters/P2168/P2168Diagnostics.h"
#include "MagicStar/PacketAdapters/P2168/P2168Inventory.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerChat.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerRequests.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerSkin.h"
#include "MagicStar/PacketAdapters/P2168/P2168ResourcePacks.h"
#include "MagicStar/PacketAdapters/P2168/P2168StackRequest.h"
#include "MagicStar/PacketAdapters/P2225/P2225ChunkConversion.h"
#include "MagicStar/PacketAdapters/P2225/P2225Roster.h"

namespace magicstar::packet_adapters {

struct P2168IngressPlayerView {
  std::optional<std::uint64_t> runtimeId;
  std::optional<std::int64_t> uniqueId;
  std::optional<std::string_view> boundUuid;
};

enum class P2168IngressCommit {
  Unaccepted,
  Discard,
  CurrentBinding,
  AnnouncedPlayer,
  CurrentPlayer,
  BoundPlayer,
  SpawnedPlayer,
  ConnectionService,
  BoundPlayerAndItemBinding,
};

struct P2168PreparedIngress {
  P2168IngressCommit commit = P2168IngressCommit::Unaccepted;
  std::optional<std::string> replacement;
};

// A successful projection still needs the corresponding live-session check.
[[nodiscard]] inline P2168PreparedIngress PrepareP2168IngressPayload(
    std::string_view frame, std::uint32_t header, std::size_t headerSize,
    const P2168IngressPlayerView& player,
    const P2168TransactionResolvers& transaction,
    InventoryRequestObservation* observation = nullptr) {
  using Commit = P2168IngressCommit;
  const auto id = header & 0x3ffU;
  const bool primary = header == id;
  const auto body = frame.substr(headerSize);
  const auto namesAnnouncedPlayer = [&](std::optional<std::uint64_t> runtime) {
    return primary && player.runtimeId.value_or(0) != 0 && runtime == player.runtimeId;
  };
  const auto& access = transaction.item;
  const bool inventory_player = primary && player.runtimeId && *player.runtimeId != 0 &&
      player.boundUuid && !player.boundUuid->empty() && access.binding;
  std::string converted;
  bool rewritten = false;

  switch (id) {
    case 354:
    case 356:
    case 357:
    case 358:
    case 360:
      return {Commit::Discard, {}};
    case 27:
    case 177:
    case 190:
    case 194:
      return {primary && player.boundUuid && !player.boundUuid->empty() &&
                      ValidateLegacyOptionalRequest(id, body, player.runtimeId.value_or(0))
                  ? Commit::SpawnedPlayer : Commit::Discard, {}};
    case 18:   // MoveActorAbsolute
    case 19:   // MovePlayer
    case 32:   // MobArmorEquipment
    case 39:   // SetActorData
    case 40:   // SetActorMotion
    case 41:   // SetActorLink
    case 326:  // PlayerLocation
      // BDS owns these state updates. Client movement uses PlayerAuthInput.
      return {};
    case 56:
    case 74:
    case 93:
      if (!primary || !player.runtimeId || !player.boundUuid) return {};
      if (id == 74) {
        if (!player.uniqueId ||
            !ConvertP2168BossEventToP2225(body, *player.uniqueId, converted)) return {};
        converted.insert(0, frame.substr(0, headerSize));
        return {Commit::BoundPlayer, std::move(converted)};
      }
      if (id == 93) {
        std::string nativeBody;
        if (ConvertP2168PlayerSkinToP2225(body, nativeBody) !=
                P2168PlayerSkinStatus::kConverted ||
            detail::p2225RosterPackUuid(body.substr(0, 16)) != *player.boundUuid) return {};
        converted.assign(frame.substr(0, headerSize));
        converted.append(nativeBody);
        return {Commit::BoundPlayer, std::move(converted)};
      }
      return {ValidateP2168BlockActorData(body) ? Commit::BoundPlayer : Commit::Unaccepted, {}};
    case 9:
    case 34:
    case 35:
    case 36:
    case 48:
    case 60:
    case 62:
    case 64:
    case 68:
    case 75:
    case 77:
    case 78:
    case 90:
    case 97:
    case 98:
    case 101:
    case 102:
    case 105:
    case 109:
    case 123:
    case 125:
    case 131:
    case 132:
    case 138:
    case 139:
    case 140:
    case 141:
    case 152:
    case 154:
    case 171:
    case 178:
    case 184:
    case 185:
    case 306:
    case 315:
    case 322:
    case 329:
    case 332:
    case 343: {
      if (!primary || !player.runtimeId) return {};
      if (id == 315) {
        if (!ConvertP2168DiagnosticsToP2225(body, converted)) return {};
        converted.insert(0, frame.substr(0, headerSize));
        return {Commit::CurrentPlayer, std::move(converted)};
      }
      const bool valid = id == 9 ? ValidateP2168PlayerChat(body)
                                 : ValidateP2168PlayerRequest(id, body, *player.runtimeId);
      return {valid ? Commit::CurrentPlayer : Commit::Unaccepted, {}};
    }
    case 33:
      // A client may open inventory while PlayerConnect is still being published.
      return {primary && player.runtimeId && player.boundUuid && ValidatePlayerInteract(body, *player.runtimeId)
                  ? Commit::BoundPlayer : Commit::Discard, {}};
    case 321:
      if (!primary) return {};
      [[fallthrough]];
    case 4:
    case 69:
    case 115:
    case 312: {
      BootstrapControlFrame control;
      const auto status = InspectBootstrapControlFrame(frame, control);
      return {status == BootstrapControlStatus::kValidated
                  ? Commit::CurrentBinding : Commit::Unaccepted, {}};
    }
    case 45: {  // Respawn
      const auto respawn = ReadBootstrapRespawn(body);
      return {respawn && respawn->state == 2 && namesAnnouncedPlayer(respawn->player_runtime_id)
                  ? Commit::AnnouncedPlayer : Commit::Discard, {}};
    }
    case 113: {  // SetLocalPlayerAsInitialized
      BootstrapControlFrame control;
      return {InspectBootstrapControlFrame(frame, control) == BootstrapControlStatus::kValidated &&
                      namesAnnouncedPlayer(control.player_runtime_id)
                  ? Commit::AnnouncedPlayer : Commit::Discard, {}};
    }
    case 47:
      return {ValidateP2168ContainerClose(body)
                  ? Commit::CurrentBinding : Commit::Unaccepted, {}};
    case 307:
      return {primary && player.runtimeId && ValidateP2168InventoryOptions(body)
                  ? Commit::CurrentBinding : Commit::Unaccepted, {}};
    case 323:
    case 340:
      return {primary && (id == 323 ? ValidateP2168ClientOptions(body) : body.empty())
                  ? Commit::CurrentBinding : Commit::Unaccepted, {}};
    case 94:   // SubClientLogin needs its own connection identity.
    case 135:  // This route always negotiates the chunk cache off.
    case 156:  // These two notifications have no dedicated-server handler.
    case 305:
      return {Commit::Discard, {}};
    case 5:
    case 92:
    case 155:
    case 342:
    case 350:
      return {primary && ValidateP2168PlayerServiceRequest(id, body)
                  ? Commit::ConnectionService : Commit::Discard, {}};
    case 8:
      rewritten = ConvertP2168ResourcePackResponseFrameToP2225(frame, converted) ==
                  ResourcePackConversionStatus::Converted;
      break;
    case 84:
      rewritten = ConvertP2168ResourcePackChunkRequestFrameToP2225(frame, converted) ==
                  ResourcePackConversionStatus::Converted;
      break;
    case 129:
      if (!primary) return {Commit::Discard, {}};
      rewritten = ConvertP2168ChunkControlToP2225(frame, converted) ==
                  P2225ChunkConversionStatus::Converted;
      break;
    case 175:
      if (!primary) return {Commit::Discard, {}};
      // The validated primary request already has the native wire layout.
      return {frame.size() <= kP2225ChunkBodyBudget && ValidateSubChunkRequestBody(body)
                  ? Commit::CurrentBinding : Commit::Unaccepted, {}};
    case 30:
      if (!inventory_player) return {Commit::Discard, {}};
      if (ConvertP2168InventoryTransactionFrameToP2225(frame, converted, transaction) !=
          P2168TransactionStatus::Converted) return {};
      return {Commit::BoundPlayerAndItemBinding, std::move(converted)};
    case 31: {  // PlayerEquipment
      if (!inventory_player) return {Commit::Discard, {}};
      std::size_t offset = 0;
      const auto actorRuntime = wire::readVarUInt<std::uint64_t>(body, offset);
      if (actorRuntime != player.runtimeId ||
          P2168MobEquipmentFrameToP2225(frame, converted, access) !=
              P2168InventoryStatus::Converted) return {};
      return {Commit::BoundPlayerAndItemBinding, std::move(converted)};
    }
    case 44: {  // Animate
      if (!player.boundUuid || player.boundUuid->empty()) return {Commit::Discard, {}};
      std::size_t runtimeOffset = 1;
      const auto runtime = wire::readVarUInt<std::uint64_t>(body, runtimeOffset);
      if (!namesAnnouncedPlayer(runtime) ||
          ConvertP2168AnimateFrameToP2225(frame, converted) != AnimateConversionStatus::Converted)
        return {Commit::Discard, {}};
      return {Commit::SpawnedPlayer, std::move(converted)};
    }
    case 144: {
      const P2168PlayerAuthInputResolvers resolvers{transaction, access};
      P2168PlayerAuthInputItems items;
      if (!access.binding || ConvertP2168PlayerAuthInputFrameToP2225(
              frame, converted, resolvers, &items, observation) != P2168PlayerAuthInputStatus::Converted) return {};
      if (items == P2168PlayerAuthInputItems::None)
        return {Commit::CurrentBinding, std::move(converted)};
      if (!inventory_player) return {Commit::Discard, {}};
      return {Commit::BoundPlayerAndItemBinding, std::move(converted)};
    }
    case 147:
      if (!inventory_player) return {Commit::Discard, {}};
      if (ConvertP2168ItemStackRequestFrameToP2225(frame, converted, access, nullptr, observation) !=
          P2168StackRequestStatus::Converted) return {};
      return {Commit::BoundPlayerAndItemBinding, std::move(converted)};
    default:
      // World state updates and unsupported requests have no inbound projection.
      return {};
  }
  if (!rewritten) return {};
  return {Commit::CurrentBinding, std::move(converted)};
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_INGRESS_H_
