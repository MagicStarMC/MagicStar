#pragma once

#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/Common/LegacyOptionalPackets.h"
#include "MagicStar/PacketAdapters/P2168/P2168BlockActorData.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerChat.h"
#include "MagicStar/PacketAdapters/P2193/P2193PlayerControls.h"
#include "MagicStar/PacketAdapters/Common/ResourcePackReader.h"

namespace magicstar::packet_adapters {

enum class P1001IngressRoute {
    RejectHandshake,
    Discard,
    Bootstrap,
    AnnouncedPlayer,
    ResourceResponse,
    ChunkControl,
    Gameplay,
    InputConversion,
    PlayerConversion
};

[[nodiscard]] constexpr P1001IngressRoute ClassifyP1001Ingress(std::uint32_t header) {
    using Route = P1001IngressRoute;
    const auto id = header & 0x3ffU;
    if (id == 1 || id == 193) return Route::RejectHandshake;
    if (header != id) return Route::Discard;
    switch (id) {
    case 4: case 5: case 69: case 84: case 115: case 323: case 340:
        return Route::Bootstrap;
    case 45: case 113: case 312:
        return Route::AnnouncedPlayer;
    case 8:
        return Route::ResourceResponse;
    case 129: case 135: case 175:
        return Route::ChunkControl;
    case 30: case 31: case 144: case 147:
        return Route::InputConversion;
    case 19: case 44: case 141:
        return Route::PlayerConversion;
    case 9: case 27: case 33: case 34: case 35: case 36: case 47:
    case 48: case 56: case 60: case 62: case 64: case 68: case 75:
    case 77: case 78: case 92: case 97: case 98: case 101: case 102:
    case 105: case 109: case 123: case 125: case 131: case 132:
    case 138: case 139: case 140: case 152: case 154: case 155:
    case 171: case 177: case 178: case 184: case 185: case 190:
    case 194: case 306: case 307: case 321: case 322: case 329: case 342:
    case 350:
        return Route::Gameplay;
    case 354: case 356: case 357: case 358: case 360:
    default:
        return Route::Discard;
    }
}

[[nodiscard]] inline bool ValidateP1001BootstrapRequest(
    std::uint32_t id, std::string_view frame, std::string_view body) {
    switch (id) {
    case 5:
        return body.size() <= kBootstrapControlFrameBudget &&
               ValidateP2168PlayerServiceRequest(id, body);
    case 84: {
        const auto request = ReadResourcePackChunkRequest(body);
        return request && request->chunk_index >= 0;
    }
    case 323:
        return ValidateP2168ClientOptions(body);
    case 340:
        return body.empty();
    default:
        BootstrapControlFrame control;
        return InspectBootstrapControlFrame(frame, control) == BootstrapControlStatus::kValidated;
    }
}

[[nodiscard]] inline bool ValidateP1001AnnouncedRequest(
    std::uint32_t id, std::string_view frame, std::string_view body, std::uint64_t runtime) {
    if (runtime == 0) return false;
    if (id == 45) {
        const auto respawn = ReadBootstrapRespawn(body);
        return respawn && respawn->state == 2 && respawn->player_runtime_id == runtime;
    }
    BootstrapControlFrame control;
    if (InspectBootstrapControlFrame(frame, control) != BootstrapControlStatus::kValidated) return false;
    return id == 113 ? control.player_runtime_id == runtime
                     : id == 312 && control.loading_screen_type.value_or(0) > 0;
}

[[nodiscard]] inline bool ValidateP1001GameplayRequest(
    std::uint32_t id, std::string_view frame, std::string_view body, std::uint64_t runtime) {
    if (runtime == 0) return false;
    if (IsLegacyOptionalRequest(id)) return ValidateLegacyOptionalRequest(id, body, runtime);
    switch (id) {
    case 9:
        return ValidateP2168PlayerChat(body);
    case 33: case 321: {
        BootstrapControlFrame control;
        return InspectBootstrapControlFrame(frame, control) == BootstrapControlStatus::kValidated;
    }
    case 47:
        return ValidateP2168ContainerClose(body);
    case 56:
        return ValidateP2168BlockActorData(body);
    case 68:
        return ValidateP2193PlayerControlRequest(id, body, runtime);
    case 92: case 155: case 342: case 350:
        return body.size() <= 1024 * 1024 && ValidateP2168PlayerServiceRequest(id, body);
    case 307:
        return ValidateP2168InventoryOptions(body);
    case 322:
        return ValidateP2225MovementPredictionSyncBody<130>(body);
    default:
        return ValidateP2168PlayerRequest(id, body, runtime);
    }
}

[[nodiscard]] inline bool P1001InputNamesPlayer(
    std::uint32_t id, std::string_view body, std::uint64_t runtime) {
    if (runtime == 0) return false;
    if (id != 19 && id != 31 && id != 44) return true;
    std::size_t offset = id == 44 ? 1 : 0;
    return wire::readVarUInt<std::uint64_t>(body, offset) == runtime;
}

} // namespace magicstar::packet_adapters
