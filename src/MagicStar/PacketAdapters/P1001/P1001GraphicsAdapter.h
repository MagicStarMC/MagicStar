#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

enum class P1001GraphicsStatus { Converted, Invalid, CapacityExceeded };
inline constexpr std::size_t kGraphicsBodyBudget = 1024U * 1024U;

[[nodiscard]] inline P1001GraphicsStatus convertP975GraphicsBodyToP1001(std::string_view body, std::string& output) {
    if (body.size() > kGraphicsBodyBudget - 1) { return P1001GraphicsStatus::CapacityExceeded; }
    std::size_t offset = 0;
    auto finiteScalars = [&](std::size_t count) {
        if (count > (body.size() - offset) / 4) { return false; }
        for (std::size_t index = 0; index < count; ++index) {
            if ((wire::little32(body.substr(offset + index * 4, 4)) & 0x7f800000U) == 0x7f800000U) { return false; }
        }
        offset += count * 4;
        return true;
    };
    auto keyframes = wire::readVarUInt<std::uint32_t>(body, offset);
    if (!keyframes || *keyframes > (body.size() - offset) / 16 || !finiteScalars(static_cast<std::size_t>(*keyframes) * 4)) {
        return P1001GraphicsStatus::Invalid;
    }
    for (unsigned components : {1U, 3U}) {
        if (offset == body.size() || static_cast<std::uint8_t>(body[offset]) > 1) { return P1001GraphicsStatus::Invalid; }
        bool present = body[offset++] == 1;
        if (present && !finiteScalars(components)) { return P1001GraphicsStatus::Invalid; }
    }
    auto nameLength = wire::readVarUInt<std::uint32_t>(body, offset);
    if (!nameLength || *nameLength > body.size() - offset) { return P1001GraphicsStatus::Invalid; }
    offset += *nameLength;
    if (body.size() - offset != 2 || static_cast<std::uint8_t>(body[offset + 1]) > 1) {
        return P1001GraphicsStatus::Invalid;
    }
    std::string converted;
    converted.reserve(body.size() + 1);
    converted.append(body.substr(0, offset));
    converted.push_back('\0'); // Native biome-wide scope has no player identity to translate.
    converted.append(body.substr(offset));
    output.swap(converted);
    return P1001GraphicsStatus::Converted;
}

} // namespace magicstar::packet_adapters
