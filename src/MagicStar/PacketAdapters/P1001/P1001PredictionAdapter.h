#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

enum class P1001PredictionStatus { Valid, Invalid, CapacityExceeded };
inline constexpr std::size_t kPredictionFrameBudget = 128;

// Native serialization is verified before enabling this unchanged-wire boundary.
[[nodiscard]] inline P1001PredictionStatus validateP1001PredictionFrame(std::string_view frame) {
    if (frame.size() > kPredictionFrameBudget) {
        return P1001PredictionStatus::CapacityExceeded;
    }
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 322 || !wire::readBitset<130>(frame, offset)) {
        return P1001PredictionStatus::Invalid;
    }
    if (frame.size() - offset < 48) {
        return P1001PredictionStatus::Invalid;
    }
    for (unsigned index = 0; index < 12; ++index) {
        if ((wire::little32(frame.substr(offset + index * 4, 4)) & 0x7f800000U) == 0x7f800000U) {
            return P1001PredictionStatus::Invalid;
        }
    }
    offset += 48;
    if (!wire::readVarUInt<std::uint64_t>(frame, offset) || frame.size() - offset != 1
        || static_cast<std::uint8_t>(frame[offset]) > 1) {
        return P1001PredictionStatus::Invalid;
    }
    return P1001PredictionStatus::Valid;
}

} // namespace magicstar::packet_adapters
