#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225MovementRequests.h"

#include <optional>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

// Actor flags are an append-only prefix in these releases. Narrowing a
// newer bitset would let a client describe flags its version never defined.
[[nodiscard]] inline bool ConvertLegacyPredictionToP2225(
    int protocol, std::string_view body, std::string& output) {
    // At most 19 flag bytes, nine floats, ten bytes of ID and one boolean.
    if (body.size() > 66) return false;
    std::size_t offset = 0;
    std::optional<std::string_view> flags;
    switch (protocol) {
    case 776: flags = wire::readBitset<120>(body, offset); break;
    case 786: flags = wire::readBitset<123>(body, offset); break;
    case 800: flags = wire::readBitset<124>(body, offset); break;
    case 818: case 819: case 827: flags = wire::readBitset<125>(body, offset); break;
    case 844: case 859: case 860: flags = wire::readBitset<126>(body, offset); break;
    case 898: case 924: case 944: flags = wire::readBitset<127>(body, offset); break;
    default: return false;
    }
    if (!flags || body.size() - offset < 36) return false;
    offset += 36;
    // The 2225 writer emits friction 1, bounciness 0 and air drag 1 when
    // these three movement attributes are absent. Keep the predicted actor
    // (possibly a vehicle) and all earlier fields byte-for-byte.
    std::string converted(body.substr(0, offset));
    converted.append("\0\0\x80\x3f\0\0\0\0\0\0\x80\x3f", 12);
    converted.append(body.substr(offset));
    if (protocol == 776) converted.push_back('\0');
    if (!ValidateP2225MovementPredictionSyncBody(converted)) return false;
    output.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
