#pragma once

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
};

// A local resource budget for selected plaintext frames, not a wire limit.
inline constexpr std::size_t kChunkRequestFrameBudget = 1024U * 1024U;

namespace detail {

inline std::optional<std::uint32_t> readInboundVarUInt32(std::string_view frame, std::size_t& offset) {
    std::uint32_t value = 0;
    for (unsigned index = 0; index < 5; ++index) {
        if (offset == frame.size()) {
            return std::nullopt;
        }
        auto byte = static_cast<std::uint8_t>(frame[offset++]);
        if (index == 4 && byte > 0x0fU) {
            return std::nullopt;
        }
        auto payload = static_cast<std::uint32_t>(byte & 0x7fU);
        value |= payload << (index * 7);
        if ((byte & 0x80U) == 0) {
            if (index != 0 && payload == 0) {
                return std::nullopt;
            }
            return value;
        }
    }
    return std::nullopt;
}

inline std::uint32_t inboundLittle32(std::string_view bytes) {
    std::uint32_t value = 0;
    for (unsigned index = 0; index < 4; ++index) {
        value |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[index])) << (index * 8);
    }
    return value;
}

inline void appendInboundVarUInt32(std::string& frame, std::uint32_t value) {
    while (value >= 0x80U) {
        frame.push_back(static_cast<char>((value & 0x7fU) | 0x80U));
        value >>= 7;
    }
    frame.push_back(static_cast<char>(value));
}

} // namespace detail

[[nodiscard]] inline bool p1001RequestNeedsForwardedLogin(std::string_view frame) {
    std::size_t offset = 0;
    auto header = detail::readInboundVarUInt32(frame, offset);
    return header && ((*header & 0x3ffU) == 84 || (*header & 0x3ffU) == 135 || (*header & 0x3ffU) == 175);
}

// The caller provides exactly one plaintext packet after native decryption/decompression/unbatching.
// Preserve unrelated bodies without interpreting them, including all Login and handshake data.
[[nodiscard]] inline P1001InboundStatus convertP1001InboundPacket(
    std::string_view clientFrame,
    std::string& canonicalFrame
) {
    std::size_t offset = 0;
    auto header = detail::readInboundVarUInt32(clientFrame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) == 0) {
        return P1001InboundStatus::InvalidHeader;
    }
    auto packetId = *header & 0x3ffU;
    if (packetId == 135) {
        if (clientFrame.size() > kChunkRequestFrameBudget) {
            return P1001InboundStatus::CapacityExceeded;
        }
        auto missingCount = detail::readInboundVarUInt32(clientFrame, offset);
        if (!missingCount || *missingCount > (clientFrame.size() - offset) / 8) {
            return P1001InboundStatus::InvalidClientCacheBlobStatus;
        }
        auto missingStart = offset;
        auto missingBytes = static_cast<std::size_t>(*missingCount) * 8;
        auto foundCountStart = missingStart + missingBytes;
        auto foundStart = foundCountStart;
        auto foundCount = detail::readInboundVarUInt32(clientFrame, foundStart);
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
        auto nameLength = detail::readInboundVarUInt32(clientFrame, offset);
        auto remaining = clientFrame.size() - offset;
        if (!nameLength || remaining < 4 || *nameLength != remaining - 4) {
            return P1001InboundStatus::InvalidResourcePackChunkRequest;
        }
        auto chunkBits = detail::inboundLittle32(clientFrame.substr(clientFrame.size() - 4));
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
    auto dimension = detail::readInboundVarUInt32(clientFrame, offset);
    if (!dimension) {
        return P1001InboundStatus::InvalidSubChunkRequest;
    }
    auto dimensionEnd = offset;
    auto count = detail::readInboundVarUInt32(clientFrame, offset);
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
        auto bits = detail::inboundLittle32(centers.substr(index * 4, 4));
        auto zigzag = (bits << 1) ^ (0U - (bits >> 31));
        detail::appendInboundVarUInt32(converted, zigzag);
    }
    for (unsigned index = 0; index < 4; ++index) {
        converted.push_back(static_cast<char>((*count >> (index * 8)) & 0xffU));
    }
    converted.append(clientFrame.substr(offset, offsetBytes));
    canonicalFrame.swap(converted);
    return P1001InboundStatus::Converted;
}

} // namespace magicstar::packet_adapters
