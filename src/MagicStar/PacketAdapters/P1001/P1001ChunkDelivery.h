#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/Common/NetworkSubChunkView.h"

#include <bit>

namespace magicstar::packet_adapters {

enum class P1001ChunkDeliveryStatus { Uncached, Invalid, CachedUnsupported, CapacityExceeded };
inline constexpr std::size_t kChunkDeliveryBodyBudget = 8U * 1024U * 1024U;

[[nodiscard]] inline P1001ChunkDeliveryStatus validateUncachedLevelChunkBody(std::string_view body) {
    if (body.size() > kChunkDeliveryBodyBudget) { return P1001ChunkDeliveryStatus::CapacityExceeded; }
    std::size_t offset = 0;
    for (unsigned field = 0; field < 3; ++field) {
        if (!wire::readVarUInt<std::uint32_t>(body, offset)) { return P1001ChunkDeliveryStatus::Invalid; }
    }
    auto count = wire::readVarUInt<std::uint32_t>(body, offset);
    if (!count) { return P1001ChunkDeliveryStatus::Invalid; }
    if (*count == 0xfffffffeU) {
        if (body.size() - offset < 2) { return P1001ChunkDeliveryStatus::Invalid; }
        offset += 2;
    }
    if (offset == body.size() || static_cast<std::uint8_t>(body[offset]) > 1) {
        return P1001ChunkDeliveryStatus::Invalid;
    }
    if (body[offset++] != 0) { return P1001ChunkDeliveryStatus::CachedUnsupported; }
    auto length = wire::readVarUInt<std::uint32_t>(body, offset);
    return length && *length == body.size() - offset
        ? P1001ChunkDeliveryStatus::Uncached : P1001ChunkDeliveryStatus::Invalid;
}

[[nodiscard]] inline P1001ChunkDeliveryStatus validateUncachedSubChunkBody(std::string_view body) {
    if (body.size() > kChunkDeliveryBodyBudget) { return P1001ChunkDeliveryStatus::CapacityExceeded; }
    if (body.empty() || static_cast<std::uint8_t>(body[0]) > 1) { return P1001ChunkDeliveryStatus::Invalid; }
    if (body[0] != 0) { return P1001ChunkDeliveryStatus::CachedUnsupported; }
    std::size_t offset = 1;
    std::int32_t centreY = 0;
    for (unsigned field = 0; field < 4; ++field) {
        auto value = wire::readVarUInt<std::uint32_t>(body, offset);
        if (!value) { return P1001ChunkDeliveryStatus::Invalid; }
        if (field == 2) { centreY = std::bit_cast<std::int32_t>((*value >> 1) ^ (0U - (*value & 1U))); }
    }
    if (body.size() - offset < 4) { return P1001ChunkDeliveryStatus::Invalid; }
    auto count = wire::little32(body.substr(offset, 4));
    offset += 4;
    if (count > (body.size() - offset) / 7) { return P1001ChunkDeliveryStatus::Invalid; }
    for (std::uint32_t entry = 0; entry < count; ++entry) {
        if (body.size() - offset < 4) { return P1001ChunkDeliveryStatus::Invalid; }
        auto result = static_cast<std::uint8_t>(body[offset + 3]);
        auto relativeY = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(body[offset + 1]));
        if (result < 1 || result > 6) { return P1001ChunkDeliveryStatus::Invalid; }
        offset += 4;
        auto length = wire::readVarUInt<std::uint32_t>(body, offset);
        if (!length || *length > body.size() - offset) { return P1001ChunkDeliveryStatus::Invalid; }
        if (result == 1) {
            auto subchunk = NetworkSubChunkView::readPrefix(body.substr(offset, *length));
            if (!subchunk || static_cast<std::int64_t>(centreY) + relativeY != subchunk->absoluteY()) {
                return P1001ChunkDeliveryStatus::Invalid;
            }
        }
        offset += *length;
        for (unsigned map = 0; map < 2; ++map) {
            if (offset == body.size()) { return P1001ChunkDeliveryStatus::Invalid; }
            auto type = static_cast<std::uint8_t>(body[offset++]);
            if (type > 4) { return P1001ChunkDeliveryStatus::Invalid; }
            if (type == 1) {
                if (body.size() - offset < 256) { return P1001ChunkDeliveryStatus::Invalid; }
                offset += 256;
            }
        }
    }
    // Inner storage palettes and block entities stay opaque until their target mapping is independently established.
    return offset == body.size() ? P1001ChunkDeliveryStatus::Uncached : P1001ChunkDeliveryStatus::Invalid;
}

} // namespace magicstar::packet_adapters
