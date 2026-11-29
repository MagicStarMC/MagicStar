#pragma once

#include "MagicStar/PacketAdapters/Common/AdapterContract.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace magicstar::packet_adapters {

enum class FixtureSourceKind : std::uint8_t {
    SyntheticProtocolOnly,
    ReferenceSchema,
    CapturedRedacted,
};

enum class FixtureRedaction : std::uint8_t {
    NotApplicable,
    MetadataOnly,
    PayloadRedacted,
};

enum class FixtureCompression : std::uint8_t {
    Uncompressed,
    Zlib,
    Snappy,
};

enum class FixtureValidation : std::uint8_t {
    Valid,
    InvalidSchemaVersion,
    MissingProvenance,
    InvalidSource,
    InvalidProtocol,
    InvalidDirection,
    InvalidPair,
    InvalidPacketIdentity,
    InvalidCompression,
    InvalidLength,
    InvalidHash,
    ForbiddenMarker,
    PayloadTooLarge,
    InvalidRedaction,
    InternalError,
};

inline constexpr std::uint32_t kFixtureSchemaVersion = 1;
inline constexpr std::size_t kMaxFixturePayloadBytes = 1u << 20;
inline constexpr std::size_t kMaxFixtureMetadataBytes = 4096;

namespace detail {

inline constexpr std::array<std::string_view, 14> kForbiddenMetadataMarkers{
    "jwt",
    "private key",
    "private_key",
    "certificate",
    "access token",
    "access_token",
    "refresh token",
    "refresh_token",
    "secret",
    "xuid",
    "guid",
    "identity chain",
    "identity_chain",
    "client data",
};

inline constexpr std::array<std::string_view, 10> kForbiddenPayloadMarkers{
    "-----begin",
    "eyj",
    "authorization: bearer",
    "authorization:bearer",
    "access_token=",
    "refreshtoken=",
    "xuid=",
    "guid=",
    "private_key",
    "identity_chain",
};

[[nodiscard]] constexpr char lowerAscii(char value) noexcept {
    return value >= 'A' && value <= 'Z' ? static_cast<char>(value + ('a' - 'A')) : value;
}

[[nodiscard]] constexpr bool containsInsensitive(
    std::string_view text,
    std::string_view needle
) noexcept {
    if (needle.empty() || needle.size() > text.size()) {
        return false;
    }
    for (std::size_t offset = 0; offset + needle.size() <= text.size(); ++offset) {
        bool match = true;
        for (std::size_t index = 0; index < needle.size(); ++index) {
            if (lowerAscii(text[offset + index]) != lowerAscii(needle[index])) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] constexpr bool containsForbiddenMetadataMarker(std::string_view text) noexcept {
    for (auto marker : kForbiddenMetadataMarkers) {
        if (containsInsensitive(text, marker)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] constexpr bool containsForbiddenPayloadMarker(
    std::span<std::uint8_t const> payload
) noexcept {
    for (auto marker : kForbiddenPayloadMarkers) {
        if (marker.size() > payload.size()) {
            continue;
        }
        for (std::size_t offset = 0; offset + marker.size() <= payload.size(); ++offset) {
            bool match = true;
            for (std::size_t index = 0; index < marker.size(); ++index) {
                auto value = static_cast<char>(payload[offset + index]);
                if (lowerAscii(value) != lowerAscii(marker[index])) {
                    match = false;
                    break;
                }
            }
            if (match) {
                return true;
            }
        }
    }
    return false;
}

[[nodiscard]] constexpr bool validSourceKind(FixtureSourceKind value) noexcept {
    switch (value) {
    case FixtureSourceKind::SyntheticProtocolOnly:
    case FixtureSourceKind::ReferenceSchema:
    case FixtureSourceKind::CapturedRedacted:
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool validRedaction(FixtureRedaction value) noexcept {
    switch (value) {
    case FixtureRedaction::NotApplicable:
    case FixtureRedaction::MetadataOnly:
    case FixtureRedaction::PayloadRedacted:
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool validCompression(FixtureCompression value) noexcept {
    switch (value) {
    case FixtureCompression::Uncompressed:
    case FixtureCompression::Zlib:
    case FixtureCompression::Snappy:
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool validDirection(PacketDirection value) noexcept {
    switch (value) {
    case PacketDirection::ClientToServer:
    case PacketDirection::ServerToClient:
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool validProtocol(ProtocolId value) noexcept {
    return value == 944 || value == 975 || value == 1001;
}

[[nodiscard]] constexpr bool validLowerHex(std::string_view value) noexcept {
    if (value.size() != 64) {
        return false;
    }
    for (char character : value) {
        if (!((character >= '0' && character <= '9') || (character >= 'a' && character <= 'f'))) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] constexpr std::uint32_t rotr(std::uint32_t value, unsigned amount) noexcept {
    return (value >> amount) | (value << (32 - amount));
}

} // namespace detail

// This helper is deliberately independent of LL/BDS and third-party crypto libraries.
// It hashes the bytes supplied by the caller; validation applies the fixture size limit first.
[[nodiscard]] inline std::string sha256Hex(std::span<std::uint8_t const> input) {
    static constexpr std::array<std::uint32_t, 64> constants{
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4,
        0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
        0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f,
        0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
        0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc,
        0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
        0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116,
        0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7,
        0xc67178f2,
    };
    std::vector<std::uint8_t> data(input.begin(), input.end());
    auto bitLength = static_cast<std::uint64_t>(data.size()) * 8;
    data.push_back(0x80);
    while (data.size() % 64 != 56) {
        data.push_back(0);
    }
    for (int shift = 7; shift >= 0; --shift) {
        data.push_back(static_cast<std::uint8_t>(bitLength >> (shift * 8)));
    }

    std::array<std::uint32_t, 8> hash{
        0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
        0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
    };
    for (std::size_t offset = 0; offset < data.size(); offset += 64) {
        std::array<std::uint32_t, 64> words{};
        for (int index = 0; index < 16; ++index) {
            auto base = offset + static_cast<std::size_t>(index * 4);
            words[index] = (static_cast<std::uint32_t>(data[base]) << 24)
                | (static_cast<std::uint32_t>(data[base + 1]) << 16)
                | (static_cast<std::uint32_t>(data[base + 2]) << 8)
                | static_cast<std::uint32_t>(data[base + 3]);
        }
        for (int index = 16; index < 64; ++index) {
            auto s0 = detail::rotr(words[index - 15], 7) ^ detail::rotr(words[index - 15], 18)
                ^ (words[index - 15] >> 3);
            auto s1 = detail::rotr(words[index - 2], 17) ^ detail::rotr(words[index - 2], 19)
                ^ (words[index - 2] >> 10);
            words[index] = words[index - 16] + s0 + words[index - 7] + s1;
        }

        auto a = hash[0];
        auto b = hash[1];
        auto c = hash[2];
        auto d = hash[3];
        auto e = hash[4];
        auto f = hash[5];
        auto g = hash[6];
        auto h = hash[7];
        for (int index = 0; index < 64; ++index) {
            auto s1 = detail::rotr(e, 6) ^ detail::rotr(e, 11) ^ detail::rotr(e, 25);
            auto choose = (e & f) ^ ((~e) & g);
            auto temporary1 = h + s1 + choose + constants[index] + words[index];
            auto s0 = detail::rotr(a, 2) ^ detail::rotr(a, 13) ^ detail::rotr(a, 22);
            auto majority = (a & b) ^ (a & c) ^ (b & c);
            auto temporary2 = s0 + majority;
            h = g;
            g = f;
            f = e;
            e = d + temporary1;
            d = c;
            c = b;
            b = a;
            a = temporary1 + temporary2;
        }
        hash[0] += a;
        hash[1] += b;
        hash[2] += c;
        hash[3] += d;
        hash[4] += e;
        hash[5] += f;
        hash[6] += g;
        hash[7] += h;
    }

    static constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(64);
    for (auto word : hash) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            auto byte = static_cast<std::uint8_t>(word >> shift);
            result.push_back(hex[byte >> 4]);
            result.push_back(hex[byte & 0x0f]);
        }
    }
    return result;
}

struct FixtureEnvelope {
    std::uint32_t schemaVersion{};
    FixtureSourceKind sourceKind{};
    std::string sourceId;
    std::string sourceBuild;
    ProtocolId clientProtocol{};
    ProtocolId canonicalProtocol{};
    PacketDirection direction{};
    ProtocolPair protocols{};
    PacketId packetId{};
    std::string packetName;
    FixtureCompression compression{};
    std::uint32_t rawLength{};
    std::uint32_t encodedLength{};
    std::string payloadSha256;
    FixtureRedaction redaction{};
    std::vector<std::uint8_t> payload;

    [[nodiscard]] FixtureValidation validate() const noexcept {
        try {
            if (schemaVersion != kFixtureSchemaVersion) {
                return FixtureValidation::InvalidSchemaVersion;
            }
            if (!detail::validSourceKind(sourceKind)) {
                return FixtureValidation::InvalidSource;
            }
            if (!detail::validRedaction(redaction)) {
                return FixtureValidation::InvalidRedaction;
            }
            if (!detail::validCompression(compression)) {
                return FixtureValidation::InvalidCompression;
            }
            if (!detail::validDirection(direction)) {
                return FixtureValidation::InvalidDirection;
            }
            if (sourceId.empty() || sourceBuild.empty()) {
                return FixtureValidation::MissingProvenance;
            }
            if (sourceId.size() > kMaxFixtureMetadataBytes || sourceBuild.size() > kMaxFixtureMetadataBytes) {
                return FixtureValidation::InvalidSource;
            }
            if (sourceId.find_first_of("\r\n") != std::string::npos
                || sourceBuild.find_first_of("\r\n") != std::string::npos) {
                return FixtureValidation::InvalidSource;
            }
            if (canonicalProtocol != 975 || !detail::validProtocol(clientProtocol)
                || !detail::validProtocol(protocols.source) || !detail::validProtocol(protocols.target)) {
                return FixtureValidation::InvalidProtocol;
            }
            auto expectedPair = direction == PacketDirection::ClientToServer
                ? ProtocolPair{clientProtocol, canonicalProtocol}
                : ProtocolPair{canonicalProtocol, clientProtocol};
            if (protocols != expectedPair) {
                return FixtureValidation::InvalidPair;
            }
            if (packetId == 0 || packetName.empty()) {
                return FixtureValidation::InvalidPacketIdentity;
            }
            if (packetName.size() > kMaxFixtureMetadataBytes
                || packetName.find_first_of("\r\n") != std::string::npos) {
                return FixtureValidation::InvalidPacketIdentity;
            }
            if (detail::containsForbiddenMetadataMarker(sourceId)
                || detail::containsForbiddenMetadataMarker(sourceBuild)
                || detail::containsForbiddenMetadataMarker(packetName)) {
                return FixtureValidation::ForbiddenMarker;
            }
            if (payload.size() > kMaxFixturePayloadBytes || rawLength > kMaxFixturePayloadBytes
                || encodedLength > kMaxFixturePayloadBytes) {
                return FixtureValidation::PayloadTooLarge;
            }

            if (sourceKind != FixtureSourceKind::CapturedRedacted) {
                if (redaction != FixtureRedaction::NotApplicable || !payload.empty() || rawLength != 0
                    || encodedLength != 0 || !payloadSha256.empty()) {
                    return FixtureValidation::InvalidRedaction;
                }
                return FixtureValidation::Valid;
            }

            if (redaction == FixtureRedaction::MetadataOnly) {
                if (!payload.empty() || rawLength != 0 || encodedLength != 0 || !payloadSha256.empty()) {
                    return FixtureValidation::InvalidRedaction;
                }
                return FixtureValidation::Valid;
            }
            if (redaction != FixtureRedaction::PayloadRedacted) {
                return FixtureValidation::InvalidRedaction;
            }
            // Compressed captures cannot be scanned for secrets until a bounded decompressor exists.
            if (compression != FixtureCompression::Uncompressed) {
                return FixtureValidation::InvalidCompression;
            }
            if (rawLength != payload.size() || encodedLength != payload.size()) {
                return FixtureValidation::InvalidLength;
            }
            if (detail::containsForbiddenPayloadMarker(payload)) {
                return FixtureValidation::ForbiddenMarker;
            }
            if (!detail::validLowerHex(payloadSha256)) {
                return FixtureValidation::InvalidHash;
            }
            if (payloadSha256 != sha256Hex(payload)) {
                return FixtureValidation::InvalidHash;
            }
            return FixtureValidation::Valid;
        } catch (...) {
            return FixtureValidation::InternalError;
        }
    }

    [[nodiscard]] bool valid() const noexcept {
        return validate() == FixtureValidation::Valid;
    }

    // This is protocol/direction evidence, not proof that a payload was captured from the wire.
    [[nodiscard]] bool isAdapterEvidence() const noexcept {
        return valid() && clientProtocol != 975;
    }

    [[nodiscard]] bool hasWirePayloadEvidence() const noexcept {
        return valid() && sourceKind == FixtureSourceKind::CapturedRedacted
            && redaction == FixtureRedaction::PayloadRedacted;
    }
};

} // namespace magicstar::packet_adapters
