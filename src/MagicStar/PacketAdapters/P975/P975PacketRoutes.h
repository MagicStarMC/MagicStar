#pragma once

#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"

#include <cstdint>

namespace magicstar::packet_adapters {

enum class P975ClientRoute { Discard, Bootstrap, AnnouncedPlayer, World, SpawnedWorld };

[[nodiscard]] constexpr P975ClientRoute ClassifyP975ClientPacket(std::uint32_t id) {
    using Route = P975ClientRoute;
    if (IsAnnouncedPlayerRequest(id)) return Route::AnnouncedPlayer;
    switch (id) {
    case 4: case 5: case 8: case 69: case 84: case 115: case 323: case 340:
        return Route::Bootstrap;
    case 34: case 35: case 68: case 97: case 125: case 184: case 185:
    case 60: case 62: case 64: case 74: case 75: case 98: case 105: case 109:
    case 139: case 177: case 178:
    case 131: case 141: case 154: case 306:
    case 9: case 19: case 27: case 30: case 31: case 33: case 36: case 44:
    case 47: case 48: case 56: case 77: case 93: case 101: case 102:
    case 123: case 129: case 135: case 138: case 140: case 144: case 147: case 152:
    case 175: case 307: case 321:
        return Route::World;
    default:
        return Route::Discard;
    }
}

// Early 1.21 also uses the shared classifier above. Only the signed-Y
// 944/975 editors have the verified 1001 wire layout.
[[nodiscard]] constexpr P975ClientRoute ClassifyP975ClientPacket(int protocol, std::uint32_t header) {
    if (protocol != 924 && protocol != 944 && protocol != 975) return P975ClientRoute::Discard;
    if (header == 322 || header == 332 || (header == 343 && protocol != 924))
        return P975ClientRoute::SpawnedWorld;
    if (header == 78 || header == 90 || header == 132)
        return protocol == 924 ? P975ClientRoute::Discard : P975ClientRoute::SpawnedWorld;
    return ClassifyP975ClientPacket(header);
}

[[nodiscard]] constexpr bool OmitP975ServerPacket(std::uint32_t id) {
    switch (id) {
    case 16: case 324: case 351: case 352:
    case 353: case 354: case 355: case 356: case 357: case 358: case 359: case 360:
        return true;
    default:
        return false;
    }
}

} // namespace magicstar::packet_adapters
