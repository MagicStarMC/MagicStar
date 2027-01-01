#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerChat.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerRequests.h"
#include "MagicStar/PacketAdapters/P2193/P2193PlayerAppearance.h"
#include "MagicStar/PacketAdapters/P2225/P2225MovementRequests.h"
#include "MagicStar/PacketAdapters/P2259/P2259BlockItems.h"
#include "MagicStar/PacketAdapters/P2259/P2259Movement.h"
#include "MagicStar/PacketAdapters/Preview/PreviewBackendProjection.h"
#include "MagicStar/PacketAdapters/Preview/PreviewCommandEditors.h"

namespace magicstar::packet_adapters::p2259 {

// Shared IDs from the 26.60 and 26.70 release schemas. Do not treat a missing
// projection as evidence that an unknown or newly introduced packet is shared.
[[nodiscard]] constexpr bool SharedServerPacket(PacketId id) {
    switch (id) {
    case 2: case 3: case 6: case 10: case 14: case 16: case 17: case 18: case 19:
    case 22: case 26: case 27: case 28: case 29: case 33:
    case 38: case 40: case 41: case 42: case 43: case 44: case 45: case 46: case 47:
    case 48: case 51: case 54: case 56: case 59: case 60: case 61: case 62:
    case 63: case 64: case 65: case 66: case 67: case 68: case 69: case 70: case 72: case 73:
    case 74: case 75: case 76: case 80: case 81: case 82: case 83: case 87: case 88: case 89:
    case 91: case 93: case 96: case 99: case 100: case 101: case 103: case 104: case 105:
    case 106: case 107: case 108: case 111: case 112: case 114: case 115: case 118:
    case 119: case 121: case 122: case 124: case 125: case 130: case 131: case 133:
    case 137: case 138: case 139: case 141: case 142: case 146: case 149:
    case 150: case 151: case 153: case 155: case 156: case 157: case 158: case 159: case 161:
    case 162: case 164: case 165: case 168: case 169: case 170: case 171:
    case 176: case 177: case 179: case 180: case 181: case 182: case 183: case 184: case 186:
    case 187: case 188: case 189: case 191: case 192: case 194: case 196: case 198:
    case 300: case 302: case 303: case 304: case 305: case 307: case 308: case 309: case 310:
    case 313: case 314: case 316: case 318: case 320: case 321: case 324: case 325: case 326:
    case 327: case 328: case 331: case 333: case 334: case 335: case 336: case 337: case 338:
    case 339: case 341: case 344: case 346: case 347: case 348: case 349: case 351: case 352: case 353: case 355:
        return true;
    default: return false;
    }
}

[[nodiscard]] constexpr bool BootstrapRequest(PacketId id) {
    switch (id) {
    case 4: case 8: case 69: case 84: case 115: case 129: case 323: case 340: return true;
    default: return false;
    }
}

enum class Ingress { Original, Projected, Discard };

[[nodiscard]] inline Ingress ProjectRequest(
    PacketId id, std::string_view body, std::string& output, std::uint64_t playerRuntimeId = 0,
    SwapOffhandObservation* swap = nullptr) {
    if (swap && id != 144) *swap = {};
    if (id == 129) {
        // The backend's blob hashes identify unprojected terrain.
        if (body.size() != 1 || static_cast<unsigned char>(body[0]) > 1) return Ingress::Discard;
        output.assign(1, '\0');
        return Ingress::Projected;
    }
    if (BootstrapRequest(id)) return Ingress::Original;
    if (IsAnnouncedPlayerRequest(id))
        return ValidateAnnouncedPlayerRequest(id, body, playerRuntimeId) ? Ingress::Original : Ingress::Discard;
    switch (id) {
    case 9:
        // Queue exists only on parameterized notifications. Player chat
        // uses the native layout and must not admit those server variants.
        return ValidateP2168PlayerChat(body) ? Ingress::Original : Ingress::Discard;
    case 31:
        return ProjectHeldSelection(body, playerRuntimeId, output) ? Ingress::Projected : Ingress::Discard;
    case 123:
        return ProjectBlockSound(body, output, ResolveNativeBlock) ? Ingress::Projected : Ingress::Discard;
    case 33:
        return ValidatePlayerInteract(body, playerRuntimeId) ? Ingress::Original : Ingress::Discard;
    case 19: case 27: case 34: case 35: case 44: case 47: case 56:
    case 68: case 75: case 93: case 97: case 98: case 101: case 102: case 125: case 131: case 132:
    case 138: case 140: case 141: case 154: case 156: case 175: case 184: case 185: case 303:
    case 306: case 307: case 321: case 329: case 342: case 343: case 350: case 351:
    case 354: case 356: case 358: case 360:
        return Ingress::Original;
    case 48:  // PlayerHotbar
    case 60:  // SetDifficulty
    case 62:  // SetPlayerGameType
    case 64:  // SimpleEvent
    case 105: // SetDefaultGameType
    case 139: // MultiplayerSettings
        // These shared bodies carry no player ID. BDS owns selection and permissions.
        return ValidateP2168PlayerRequest(id, body, 0) ? Ingress::Original : Ingress::Discard;
    case 74:
        // Both versions carry only the boss ID. Reject server-owned updates.
        return InspectP2193BossEvent(body) == P2193BossEventKind::Request
            ? Ingress::Original : Ingress::Discard;
    case 177: { // ScriptMessage
        // Match the shared ingress limits without interpreting the opaque payload.
        if (body.size() > 1024 * 1024) return Ingress::Discard;
        detail::PacketCursor cursor(body);
        const auto channel = cursor.readString();
        cursor.string();
        return cursor.finished() && !channel.empty() && channel.size() <= 256
            ? Ingress::Original : Ingress::Discard;
    }
    case 144:
        return ProjectMovement(body, output, swap) ? Ingress::Projected : Ingress::Discard;
    case 322:
        // The extra 2259 actor flags have no meaning to 2225.
        return ValidateP2225MovementPredictionSyncBody(body) ? Ingress::Original : Ingress::Discard;
    case 77: {
        if (body.size() > preview_command::kRequestBodyBudget) return Ingress::Discard;
        const auto version = ReadP2225PlayerCommandVersion(body);
        if (!version) return Ingress::Discard;
        if (IsP2225KnownCommandVersion(*version)) return Ingress::Original;

        // 2259 gives Latest (57) a second name. Only this alias selects
        // the receiver's command catalogue. 2225 calls its own Latest 55.
        constexpr std::string_view current = "sameactorblockreplacementretainsitemsfix";
        constexpr std::string_view declared = "SameActorBlockReplacementRetainsItemsFix";
        if (*version != current && *version != declared) return Ingress::Discard;

        // The validated final string has a canonical one-byte length. Keep
        // the command, player origin, IDs and internal flag byte-for-byte.
        static_assert(current.size() == declared.size() && current.size() < 128);
        output.assign(body.substr(0, body.size() - current.size() - 1));
        output.append("\6latest");
        return Ingress::Projected;
    }
    default:
        return preview_backend::ProjectPacket({PacketDirection::ClientToServer, {2259, 2225}, id}, body, output)
            ? Ingress::Projected : Ingress::Discard;
    }
}

} // namespace magicstar::packet_adapters::p2259
