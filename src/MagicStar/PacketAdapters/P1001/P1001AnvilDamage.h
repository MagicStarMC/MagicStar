#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

enum class AnvilDamageConversionStatus { Converted, Malformed, TooLarge };
inline constexpr std::size_t kAnvilDamageFrameBudget = 18;

[[nodiscard]] inline AnvilDamageConversionStatus convertP1001AnvilDamageFrameToP2225(
    std::string_view frame, std::string& output
) {
    using Status = AnvilDamageConversionStatus;
    if (frame.size() > kAnvilDamageFrameBudget) { return Status::TooLarge; }
    std::size_t headerSize = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, headerSize);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 141) { return Status::Malformed; }
    if (headerSize == frame.size()) { return Status::Malformed; }
    auto coordinateStart = headerSize + 1;
    auto offset = coordinateStart;
    for (unsigned coordinate = 0; coordinate < 3; ++coordinate) {
        if (!wire::readVarUInt<std::uint32_t>(frame, offset)) { return Status::Malformed; }
    }
    if (offset != frame.size()) { return Status::Malformed; }
    // Native owns anvil damage; only the obsolete legacy Damage byte is removed.
    std::string converted(frame.substr(0, headerSize));
    converted.append(frame.substr(coordinateStart));
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
