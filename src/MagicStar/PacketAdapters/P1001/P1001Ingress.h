#pragma once

#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/Common/LegacyOptionalPackets.h"
#include "MagicStar/PacketAdapters/P2168/P2168BlockActorData.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerChat.h"
#include "MagicStar/PacketAdapters/P2193/P2193PlayerControls.h"
#include "MagicStar/PacketAdapters/Common/ResourcePackReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225Diagnostics.h"
#include "MagicStar/PacketAdapters/P2225/P2225CommandEditors.h"

namespace magicstar::packet_adapters {

enum class P1001IngressRoute {
    RejectHandshake,
    Discard,
    Bootstrap,
    AnnouncedPlayer,
    ResourceResponse,
    ChunkControl,
    Gameplay,
    BoundPlayer,
    BodyConversion,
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
    case 74: case 93:
        return Route::BoundPlayer;
    case 90: case 315: case 343:
        return Route::BodyConversion;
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

[[nodiscard]] inline bool ConvertP1001RequestBody(std::uint32_t id, std::string_view body, std::string& output) {
    if (body.size() > 1024 * 1024) return false;
    detail::PacketCursor cursor(body);
    std::string target;
    if (id == 90) {
        cursor.vars(3);
        cursor.string();
        const auto filtered = cursor.offset();
        cursor.string();
        cursor.string();
        cursor.booleans(2);
        cursor.signed32();
        if (!detail::ReadP2225StructureSettings(cursor)) return false;
        const auto modeOffset = cursor.offset();
        const auto mode = cursor.signed32();
        if (mode < 0 || mode > 1 || !cursor.valid()) return false;
        target.assign(body.substr(0, filtered));
        target.push_back(1);
        target.append(body.substr(filtered, modeOffset - filtered));
        target.push_back(static_cast<char>(mode));
        target.append(body.substr(cursor.offset()));
        detail::PacketCursor projected(target);
        if (!detail::ReadStructureBlockUpdateFields(projected) || !projected.finished()) return false;
    } else if (id == 343) {
        constexpr std::string_view reasons[]{"programmaticclose", "programmaticcloseall",
                                              "clientcanceled", "userbusy", "invalidform"};
        // A missing form ID cannot identify a specific open screen on the backend.
        if (!cursor.boolean()) return false;
        target.assign(cursor.readBytes(4));
        const auto reason = cursor.byte();
        if (reason >= 5 || !cursor.finished()) return false;
        target.push_back(static_cast<char>(reasons[reason].size()));
        target.append(reasons[reason]);
    } else if (id == 315) {
        cursor.skip(detail::kDiagnosticsTimingBytes);
        const auto memory = cursor.count(cursor.var32(), 9);
        cursor.skip(memory * 9U);
        const auto entities = cursor.count(cursor.var32(), 11);
        if (!cursor.valid() || body.size() + 2 * entities + 1 > 1024 * 1024) return false;
        target.reserve(body.size() + 2 * entities + 1);
        std::size_t begin = 0;
        for (unsigned i = 0; i < entities; ++i) {
            cursor.string();
            cursor.string();
            cursor.skip(detail::kDiagnosticsEntityTimingBytes);
            if (!cursor.valid()) return false;
            target.append(body.substr(begin, cursor.offset() - begin));
            target.append(2, '\0');
            begin = cursor.offset();
        }
        const auto systems = cursor.count(cursor.var32(), 1 + detail::kDiagnosticsSystemTimingBytes);
        for (unsigned i = 0; i < systems && cursor.valid(); ++i) {
            cursor.string();
            cursor.skip(detail::kDiagnosticsSystemTimingBytes);
        }
        if (!cursor.valid()) return false;
        target.append(body.substr(begin, cursor.offset() - begin));
        target.push_back(0);
        target.append(body.substr(cursor.offset()));
        if (!ReadP2225DiagnosticsCounts(target)) return false;
    } else return false;
    if (target.size() > 1024 * 1024) return false;
    output.swap(target);
    return true;
}

[[nodiscard]] inline bool P1001InputNamesPlayer(
    std::uint32_t id, std::string_view body, std::uint64_t runtime) {
    if (runtime == 0) return false;
    if (id != 19 && id != 31 && id != 44) return true;
    std::size_t offset = id == 44 ? 1 : 0;
    return wire::readVarUInt<std::uint64_t>(body, offset) == runtime;
}

} // namespace magicstar::packet_adapters
