#pragma once

#include "MagicStar/PacketAdapters/P2225ChunkDelivery.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline P2225ChunkConversionStatus convertP2225BlockUpdateToP1001(
    std::uint32_t packetId, std::string_view body, std::string& output
) {
    using Status = P2225ChunkConversionStatus;
    if (body.size() > kP2225ChunkBodyBudget) { return Status::TooLarge; }
    if (packetId != 21 && packetId != 110 && packetId != 172) { return Status::Unsupported; }
    detail::P2225ChunkCursor cursor(body);
    std::string converted;
    std::size_t copied = 0;
    bool unavailable = false;
    bool tooLarge = false;
    auto block = [&] {
        for (unsigned axis = 0; axis < 3; ++axis) { (void)cursor.signed32(); }
        auto start = cursor.offset();
        auto source = cursor.var32();
        if (!cursor.valid()) { return; }
        auto prefixSize = start - copied;
        if (prefixSize > kP2225ChunkBodyBudget - converted.size()) { tooLarge = true; return; }
        converted.append(body.substr(copied, start - copied));
        auto target = projectP2225BlockNetworkIdToP1001(source);
        if (!target) { unavailable = true; }
        std::string encoded;
        wire::appendVarUInt32(encoded, target.value_or(0));
        if (encoded.size() > kP2225ChunkBodyBudget - converted.size()) { tooLarge = true; return; }
        converted.append(encoded);
        copied = cursor.offset();
    };
    if (packetId == 172) {
        for (unsigned axis = 0; axis < 3; ++axis) { (void)cursor.signed32(); }
        for (unsigned layer = 0; layer < 2; ++layer) {
            auto count = cursor.var32();
            if (!cursor.valid() || count > cursor.remaining() / 7) { return Status::Malformed; }
            for (std::uint32_t index = 0; index < count; ++index) {
                block();
                if (tooLarge) { return Status::TooLarge; }
                (void)cursor.var32();
                (void)cursor.var64();
                (void)cursor.var32();
                if (!cursor.valid()) { return Status::Malformed; }
                if (converted.size() > kP2225ChunkBodyBudget) { return Status::TooLarge; }
            }
        }
    } else {
        block();
        if (tooLarge) { return Status::TooLarge; }
        (void)cursor.var32();
        (void)cursor.var32();
        if (packetId == 110) { (void)cursor.var64(); (void)cursor.var64(); }
    }
    if (!cursor.finished()) { return Status::Malformed; }
    if (unavailable) { return Status::Unsupported; }
    auto tail = body.substr(copied);
    if (converted.size() > kP2225ChunkBodyBudget || tail.size() > kP2225ChunkBodyBudget - converted.size()) {
        return Status::TooLarge;
    }
    converted.append(tail);
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
