#pragma once

#include <cstdint>

namespace magicstar::packet_adapters {

enum class P975ClientRoute { Discard, Bootstrap, World };

[[nodiscard]] constexpr P975ClientRoute ClassifyP975ClientPacket(std::uint32_t id) {
    using Route = P975ClientRoute;
    switch (id) {
    case 4: case 8: case 69: case 84: case 115: case 323: case 340:
        return Route::Bootstrap;
    case 34: case 35: case 68: case 97: case 125: case 184: case 185:
    case 9: case 19: case 27: case 30: case 31: case 33: case 36: case 44: case 45:
    case 47: case 48: case 56: case 77: case 93: case 101: case 102: case 113:
    case 123: case 129: case 135: case 140: case 144: case 147: case 152:
    case 175: case 307: case 312: case 321:
        return Route::World;
    default:
        return Route::Discard;
    }
}

[[nodiscard]] constexpr bool OmitP975ServerPacket(std::uint32_t id) {
    switch (id) {
    case 16: case 320: case 324: case 351: case 352:
    case 353: case 354: case 355: case 356: case 357: case 358: case 359: case 360:
        return true;
    default:
        return false;
    }
}

} // namespace magicstar::packet_adapters
