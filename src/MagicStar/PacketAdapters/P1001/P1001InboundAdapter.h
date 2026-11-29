#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P1001/P1001PredictionAdapter.h"
#include "MagicStar/PacketAdapters/P1001/P1001BossAdapter.h"
#include "MagicStar/PacketAdapters/P1001/P1001DiagnosticsAdapter.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

enum class P1001InboundStatus {
    Unchanged,
    Converted,
    InvalidHeader,
    InvalidSubChunkRequest,
    InvalidResourcePackChunkRequest,
    NegativeResourcePackChunkIndex,
    CapacityExceeded,
    InvalidClientCacheBlobStatus,
    InvalidMovementPrediction,
    InvalidBossAcknowledgement,
    InvalidDiagnostics,
    InvalidClientCacheStatus,
};

// A local resource budget for selected plaintext frames, not a wire limit.
inline constexpr std::size_t kChunkRequestFrameBudget = 1024U * 1024U;

[[nodiscard]] inline bool p1001RequestNeedsForwardedLogin(std::string_view frame) {
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    return header && ((*header & 0x3ffU) == 30 || (*header & 0x3ffU) == 74
                      || (*header & 0x3ffU) == 84 || (*header & 0x3ffU) == 123 || (*header & 0x3ffU) == 129
                      || (*header & 0x3ffU) == 135 || (*header & 0x3ffU) == 144
                      || (*header & 0x3ffU) == 175 || (*header & 0x3ffU) == 315
                      || (*header & 0x3ffU) == 322);
}

// The caller provides exactly one plaintext packet after native decryption/decompression/unbatching.
// Preserve unrelated bodies without interpreting them, including all Login and handshake data.
[[nodiscard]] inline P1001InboundStatus convertP1001InboundPacket(
    std::string_view clientFrame,
    std::string& canonicalFrame
) {
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(clientFrame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) == 0) {
        return P1001InboundStatus::InvalidHeader;
    }
    auto packetId = *header & 0x3ffU;
    if (packetId == 129) {
        if (clientFrame.size() - offset != 1 || static_cast<std::uint8_t>(clientFrame[offset]) > 1) {
            return P1001InboundStatus::InvalidClientCacheStatus;
        }
        if (clientFrame[offset] == 0) { return P1001InboundStatus::Unchanged; }
        // Blob translation is not ready; negotiate the protocol's uncached delivery option for this connection.
        std::string uncached(clientFrame);
        uncached.back() = '\0';
        canonicalFrame.swap(uncached);
        return P1001InboundStatus::Converted;
    }
    if (packetId == 315) {
        auto status = convertP1001DiagnosticsFrameToP975(clientFrame, canonicalFrame);
        if (status == P1001DiagnosticsStatus::Converted) { return P1001InboundStatus::Converted; }
        return status == P1001DiagnosticsStatus::CapacityExceeded
            ? P1001InboundStatus::CapacityExceeded : P1001InboundStatus::InvalidDiagnostics;
    }
    if (packetId == 74) {
        auto status = convertP1001BossAcknowledgementToP975(clientFrame, canonicalFrame);
        if (status == P1001BossStatus::Converted) {
            return P1001InboundStatus::Converted;
        }
        return status == P1001BossStatus::CapacityExceeded
            ? P1001InboundStatus::CapacityExceeded : P1001InboundStatus::InvalidBossAcknowledgement;
    }
    if (packetId == 322) {
        auto status = validateP1001PredictionFrame(clientFrame);
        if (status == P1001PredictionStatus::Valid) {
            return P1001InboundStatus::Unchanged;
        }
        return status == P1001PredictionStatus::CapacityExceeded
            ? P1001InboundStatus::CapacityExceeded : P1001InboundStatus::InvalidMovementPrediction;
    }
    if (packetId == 135) {
        if (clientFrame.size() > kChunkRequestFrameBudget) {
            return P1001InboundStatus::CapacityExceeded;
        }
        auto missingCount = wire::readVarUInt<std::uint32_t>(clientFrame, offset);
        if (!missingCount || *missingCount > (clientFrame.size() - offset) / 8) {
            return P1001InboundStatus::InvalidClientCacheBlobStatus;
        }
        auto missingStart = offset;
        auto missingBytes = static_cast<std::size_t>(*missingCount) * 8;
        auto foundCountStart = missingStart + missingBytes;
        auto foundStart = foundCountStart;
        auto foundCount = wire::readVarUInt<std::uint32_t>(clientFrame, foundStart);
        auto foundBytes = clientFrame.size() - foundStart;
        if (!foundCount || foundBytes % 8 != 0 || *foundCount != foundBytes / 8) {
            return P1001InboundStatus::InvalidClientCacheBlobStatus;
        }
        std::string reordered;
        reordered.reserve(clientFrame.size());
        reordered.append(clientFrame.substr(0, missingStart));
        reordered.append(clientFrame.substr(foundCountStart, foundStart - foundCountStart));
        reordered.append(clientFrame.substr(missingStart, missingBytes));
        reordered.append(clientFrame.substr(foundStart));
        canonicalFrame.swap(reordered);
        return P1001InboundStatus::Converted;
    }
    if (packetId == 84) {
        if (clientFrame.size() > kChunkRequestFrameBudget) {
            return P1001InboundStatus::CapacityExceeded;
        }
        auto nameLength = wire::readVarUInt<std::uint32_t>(clientFrame, offset);
        auto remaining = clientFrame.size() - offset;
        if (!nameLength || remaining < 4 || *nameLength != remaining - 4) {
            return P1001InboundStatus::InvalidResourcePackChunkRequest;
        }
        auto chunkBits = wire::little32(clientFrame.substr(clientFrame.size() - 4));
        if ((chunkBits & 0x80000000U) != 0) {
            return P1001InboundStatus::NegativeResourcePackChunkIndex;
        }
        return P1001InboundStatus::Unchanged;
    }
    if (packetId != 175) {
        return P1001InboundStatus::Unchanged;
    }
    // The canonical three varints plus uint32 count can grow this frame by at most six bytes.
    if (clientFrame.size() > kChunkRequestFrameBudget - 6) {
        return P1001InboundStatus::CapacityExceeded;
    }
    auto dimension = wire::readVarUInt<std::uint32_t>(clientFrame, offset);
    if (!dimension) {
        return P1001InboundStatus::InvalidSubChunkRequest;
    }
    auto dimensionEnd = offset;
    auto count = wire::readVarUInt<std::uint32_t>(clientFrame, offset);
    auto remaining = clientFrame.size() - offset;
    if (!count || remaining < 12 || (remaining - 12) % 3 != 0 || *count != (remaining - 12) / 3) {
        return P1001InboundStatus::InvalidSubChunkRequest;
    }
    auto offsetBytes = remaining - 12;
    auto centers = clientFrame.substr(offset + offsetBytes, 12);
    std::string converted;
    converted.reserve(clientFrame.size() + 6);
    converted.append(clientFrame.substr(0, dimensionEnd));
    for (unsigned index = 0; index < 3; ++index) {
        auto bits = wire::little32(centers.substr(index * 4, 4));
        auto zigzag = (bits << 1) ^ (0U - (bits >> 31));
        wire::appendVarUInt32(converted, zigzag);
    }
    for (unsigned index = 0; index < 4; ++index) {
        converted.push_back(static_cast<char>((*count >> (index * 8)) & 0xffU));
    }
    converted.append(clientFrame.substr(offset, offsetBytes));
    canonicalFrame.swap(converted);
    return P1001InboundStatus::Converted;
}

} // namespace magicstar::packet_adapters
