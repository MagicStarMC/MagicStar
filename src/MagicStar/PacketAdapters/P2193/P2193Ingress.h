#pragma once

#include <cstdint>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/LegacyOptionalPackets.h"
#include "MagicStar/PacketAdapters/P2193/P2193Camera.h"
#include "MagicStar/PacketAdapters/P2193/P2193ChatCommands.h"
#include "MagicStar/PacketAdapters/P2193/P2193DataDrivenUi.h"
#include "MagicStar/PacketAdapters/P2193/P2193EducationContent.h"
#include "MagicStar/PacketAdapters/P2193/P2193PackControls.h"
#include "MagicStar/PacketAdapters/P2193/P2193PlayerControls.h"
#include "MagicStar/PacketAdapters/P2193/P2193SharedPlay.h"
#include "MagicStar/PacketAdapters/P2193/P2193WorldContent.h"

namespace magicstar::packet_adapters {

enum class P2193IngressGate {
  World,
  SpawnedWorld,
  Discard,
  ConnectionControl,
  PlayerService,
  Camera,
  Policy,
  SpawnedPolicy,
  EarlyPack,
  Play,
  SpawnedPlay,
};

enum class P2193PlayRequest {
  Shared,
  ChatCommand,
  PlayerControl,
  PackSetting,
  BlockActorData,
  DataDrivenUi,
};

struct P2193IngressRequest {
  P2193IngressGate gate = P2193IngressGate::World;
  P2193PlayRequest play = P2193PlayRequest::Shared;
};

namespace detail {
inline P2193IngressGate P2193MaskedRequestGate(std::uint32_t id) {
  using Gate = P2193IngressGate;
  switch (id) {
    case 30: case 31: case 33: case 36: case 44: case 144: case 147: case 322:
      return Gate::SpawnedWorld;
    case 18:  // MoveActorAbsolute, superseded by authenticated input
    case 19:  // MovePlayer
    case 32:  // MobArmorEquipment, server state
    case 39:  // SetActorData
    case 40:  // SetActorMotion
    case 41:  // SetActorLink
    case 326: // PlayerLocation
    case 37:  // Deprecated ActorFall
    case 53:  // Deprecated CraftingEvent
    case 55:  // Deprecated AdventureSettings
    case 173: // Deprecated PhotoInfoRequest
    case 94:  // Split-screen uses a separate connection identity.
    case 135: // The adapted route negotiates no blob cache.
    case 156: // PacketViolationWarning, no dedicated server handler
    case 305: // RefreshEntitlements
    case 354: // Source-only stonecutter selection
    case 356: // Source-only matchmaking cancellation
    case 357: // Block passenger state is server-originating.
    case 358: // Source-only cursor drag
    case 360: // Source-only signed audio registration
      return Gate::Discard;
    case 5: case 115:
      return Gate::ConnectionControl;
    case 92: case 155: case 342: case 350:
      return Gate::PlayerService;
    case 93: case 138: case 184: case 185: case 351:
    case 27: case 177: case 190: case 194:
      return Gate::SpawnedPolicy;
    case 74: case 152: case 154: case 315:
      return Gate::Policy;
    default:
      break;
  }
  if (IsP2193CameraRequest(id)) return Gate::Camera;
  if (IsP2193WorldEditRequest(id)) return Gate::SpawnedPolicy;
  if (IsP2193EducationRequest(id)) return Gate::Policy;
  return Gate::World;
}
}  // namespace detail

[[nodiscard]] inline P2193IngressRequest ClassifyP2193IngressRequest(std::uint32_t header) {
  using Gate = P2193IngressGate;
  using Play = P2193PlayRequest;
  const auto id = header & 0x3ffU;
  const auto masked = detail::P2193MaskedRequestGate(id);
  if (masked != Gate::World) return {header == id ? masked : Gate::Discard};

  // Only masked families claim a packet before rejecting its subclient bits.
  if (header != id) return {};
  if (IsP2193EarlyPackControlRequest(id)) return {Gate::EarlyPack};
  if (IsP2193ChatCommandRequest(id)) return {Gate::SpawnedPlay, Play::ChatCommand};
  if (IsP2193PlayerControlRequest(id)) return {Gate::SpawnedPlay, Play::PlayerControl};
  if (IsP2193PlayPackControlRequest(id)) return {Gate::SpawnedPlay, Play::PackSetting};
  if (id == 56) return {Gate::SpawnedPlay, Play::BlockActorData};
  if (IsP2193DataDrivenUiRequest(id)) return {Gate::SpawnedPlay, Play::DataDrivenUi};
  if (IsP2193SharedPlayRequest(id)) {
    return {id == 47 || id == 123 || id == 307 ? Gate::SpawnedPlay : Gate::Play,
            Play::Shared};
  }
  return {};
}

[[nodiscard]] inline bool ValidateP2193PlayRequest(
    P2193PlayRequest request, std::uint32_t id, std::string_view body,
    std::uint64_t player_runtime) {
  switch (request) {
    case P2193PlayRequest::ChatCommand:
      return ValidateP2193ChatCommandRequest(id, body);
    case P2193PlayRequest::PlayerControl:
      return ValidateP2193PlayerControlRequest(id, body, player_runtime);
    case P2193PlayRequest::PackSetting:
      return ValidateP2193PackControlRequest(id, body);
    case P2193PlayRequest::BlockActorData:
      return ValidateP2193BlockActorData(body);
    case P2193PlayRequest::DataDrivenUi:
      return ValidateP2193DataDrivenUiRequest(id, body);
    case P2193PlayRequest::Shared:
      return ValidateP2193SharedPlayRequest(id, body);
  }
  return false;
}

}  // namespace magicstar::packet_adapters
