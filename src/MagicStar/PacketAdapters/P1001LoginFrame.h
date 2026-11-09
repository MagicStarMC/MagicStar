#pragma once

#include "MagicStar/PacketAdapters/PacketWire.h"

namespace magicstar::packet_adapters {

enum class P1001LoginFrameStatus { Unrelated, Ready, Invalid, CapacityExceeded };

struct P1001LoginPrefix {
    P1001LoginFrameStatus status;
    std::size_t protocolOffset = 0;
};

// Inspect only framing and the outer version. ConnectionRequest stays opaque:
// native decoding and online authentication must receive its original bytes.
[[nodiscard]] inline P1001LoginPrefix inspectP1001LoginPrefix(std::string_view frame) {
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) == 0) { return {P1001LoginFrameStatus::Invalid}; }
    if ((*header & 0x3ffU) != 1) { return {P1001LoginFrameStatus::Unrelated}; }
    if (frame.size() > 1024U * 1024U) { return {P1001LoginFrameStatus::CapacityExceeded}; }
    auto versionOffset = offset;
    if (frame.size() - offset < 4) { return {P1001LoginFrameStatus::Invalid}; }
    std::uint32_t version = 0;
    for (unsigned index = 0; index < 4; ++index) {
        version = (version << 8) | static_cast<unsigned char>(frame[offset++]);
    }
    if (version != 1001) { return {P1001LoginFrameStatus::Invalid}; }
    auto requestBytes = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!requestBytes || *requestBytes != frame.size() - offset) { return {P1001LoginFrameStatus::Invalid}; }
    return {P1001LoginFrameStatus::Ready, versionOffset};
}

// The caller owns the unchanged frame and has committed its exact route to
// LoginPrepared after a Ready inspection. No request copy or allocation occurs.
inline void prepareNativeLoginVersion(std::string& frame, P1001LoginPrefix prefix) {
    constexpr std::uint32_t nativeVersion = 975;
    for (unsigned index = 0; index < 4; ++index) {
        frame[prefix.protocolOffset + index] = static_cast<char>(nativeVersion >> ((3 - index) * 8));
    }
}

} // namespace magicstar::packet_adapters
