#pragma once

#include "MagicStar/PacketAdapters/CatalogBoundSchemaFingerprint.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace magicstar::packet_adapters {

enum class ReferenceBootstrapPacket : std::uint8_t {
    RequestNetworkSettings,
    NetworkSettings,
    PlayStatus,
};

enum class ReferenceBootstrapCodecStatus : std::uint8_t {
    Success,
    InvalidLength,
    InvalidProtocol,
    InvalidCompressionAlgorithm,
    InvalidBoolean,
    InvalidFloat,
    InvalidPlayStatus,
    OutputTooSmall,
};

enum class ReferenceBootstrapCodecTrust : std::uint8_t {
    ReferenceOnly,
};

struct ReferenceBootstrapSource {
    std::string_view repository;
    std::string_view p975Version;
    std::string_view p975Revision;
    std::string_view p1001Revision;
    std::string_view requestNetworkSettingsPath;
    std::string_view networkSettingsPath;
    std::string_view playStatusPath;
    std::string_view licenseSpdx;

    constexpr bool operator==(ReferenceBootstrapSource const&) const = default;
};

struct ReferenceBootstrapContract {
    ReferenceBootstrapPacket packet;
    AdapterKey requirementKey;
    PacketId clientWirePacketId;
    std::string_view upstreamPacketSymbol;
    std::size_t bodyLength;
    std::span<SchemaFieldDescriptor const> fields;

    constexpr bool operator==(ReferenceBootstrapContract const& other) const noexcept {
        if (packet != other.packet || requirementKey != other.requirementKey ||
            clientWirePacketId != other.clientWirePacketId ||
            upstreamPacketSymbol != other.upstreamPacketSymbol || bodyLength != other.bodyLength ||
            fields.size() != other.fields.size()) {
            return false;
        }
        for (std::size_t index = 0; index < fields.size(); ++index) {
            auto const& left = fields[index];
            auto const& right = other.fields[index];
            if (left.ordinal != right.ordinal || left.wireType != right.wireType ||
                left.cardinality != right.cardinality || left.conditionTag != right.conditionTag ||
                left.nestedSchemaTag != right.nestedSchemaTag ||
                left.enumDomainTag != right.enumDomainTag) {
                return false;
            }
        }
        return true;
    }
};

inline constexpr ReferenceBootstrapSource kReferenceBootstrapSource{
    "https://github.com/Sandertv/gophertunnel",
    "v1.56.0",
    "2fcb63f75180dc8e107abb43a80875bd4e202ccf",
    "6353c49baf32edb06fb6af7a3c9c29baff9e2f6f",
    "minecraft/protocol/packet/request_network_settings.go",
    "minecraft/protocol/packet/network_settings.go",
    "minecraft/protocol/packet/play_status.go",
    "MIT",
};

inline constexpr std::array<SchemaFieldDescriptor, 1> kRequestNetworkSettingsFields{{
    {1, SchemaWireType::Int32BigEndian, FieldCardinality::Required, {}, {},
     "protocol.975_or_1001"},
}};

inline constexpr std::array<SchemaFieldDescriptor, 5> kNetworkSettingsFields{{
    {1, SchemaWireType::UInt16LittleEndian, FieldCardinality::Required, {}, {}, {}},
    {2, SchemaWireType::UInt16LittleEndian, FieldCardinality::Required, {}, {},
     "compression_algorithm.0_1_65535"},
    {3, SchemaWireType::Bool8, FieldCardinality::Required, {}, {}, {}},
    {4, SchemaWireType::UInt8, FieldCardinality::Required, {}, {}, {}},
    {5, SchemaWireType::Float32LittleEndian, FieldCardinality::Required, {}, {}, "finite"},
}};

inline constexpr std::array<SchemaFieldDescriptor, 1> kPlayStatusFields{{
    {1, SchemaWireType::Int32BigEndian, FieldCardinality::Required, {}, {},
     "play_status.0_9"},
}};

inline constexpr std::array<ReferenceBootstrapContract, 3> kReferenceBootstrapContracts{{
    {ReferenceBootstrapPacket::RequestNetworkSettings,
     {PacketDirection::ClientToServer, {1001, 975}, 193}, 193,
     "IDRequestNetworkSettings", 4, kRequestNetworkSettingsFields},
    {ReferenceBootstrapPacket::NetworkSettings,
     {PacketDirection::ServerToClient, {975, 1001}, 143}, 143,
     "IDNetworkSettings", 10, kNetworkSettingsFields},
    {ReferenceBootstrapPacket::PlayStatus,
     {PacketDirection::ServerToClient, {975, 1001}, 2}, 2,
     "IDPlayStatus", 4, kPlayStatusFields},
}};

inline constexpr auto const& kReferenceBootstrapCodecSource = kReferenceBootstrapSource;
inline constexpr auto const& kReferenceBootstrapCodecContracts = kReferenceBootstrapContracts;

[[nodiscard]] constexpr bool validReferenceBootstrapSource(
    ReferenceBootstrapSource const& source
) noexcept {
    return source == kReferenceBootstrapSource;
}

[[nodiscard]] constexpr std::optional<ReferenceBootstrapContract>
findReferenceBootstrapContract(ReferenceBootstrapPacket packet) noexcept {
    for (auto const& contract : kReferenceBootstrapContracts) {
        if (contract.packet == packet) {
            return contract;
        }
    }
    return std::nullopt;
}

[[nodiscard]] constexpr std::optional<ReferenceBootstrapContract>
findReferenceBootstrapContractByRequirement(AdapterKey const& key) noexcept {
    for (auto const& contract : kReferenceBootstrapContracts) {
        if (contract.requirementKey == key) {
            return contract;
        }
    }
    return std::nullopt;
}

[[nodiscard]] constexpr std::optional<ReferenceBootstrapContract>
findReferenceBootstrapContractByWire(PacketDirection direction, PacketId packetId) noexcept {
    for (auto const& contract : kReferenceBootstrapContracts) {
        if (contract.requirementKey.direction == direction &&
            contract.clientWirePacketId == packetId) {
            return contract;
        }
    }
    return std::nullopt;
}

[[nodiscard]] constexpr bool validReferenceBootstrapContracts(
    std::span<ReferenceBootstrapContract const> contracts
) noexcept {
    if (contracts.size() != kReferenceBootstrapContracts.size()) {
        return false;
    }
    for (std::size_t index = 0; index < contracts.size(); ++index) {
        auto const& contract = contracts[index];
        if (!(contract == kReferenceBootstrapContracts[index])) {
            return false;
        }
        auto const catalog = kP1001ReferencePacketCatalog.findByRequirement(contract.requirementKey);
        if (!catalog.has_value() || catalog->clientWirePacketId != contract.clientWirePacketId ||
            catalog->upstreamPacketSymbol != contract.upstreamPacketSymbol ||
            catalog->status != ReferenceCatalogStatus::ReferenceOnly) {
            return false;
        }
        for (std::size_t prior = 0; prior < index; ++prior) {
            if (contracts[prior].packet == contract.packet ||
                contracts[prior].requirementKey == contract.requirementKey ||
                (contracts[prior].requirementKey.direction == contract.requirementKey.direction &&
                 contracts[prior].clientWirePacketId == contract.clientWirePacketId)) {
                return false;
            }
        }
    }
    return true;
}

[[nodiscard]] constexpr bool validReferenceBootstrapContract(
    ReferenceBootstrapContract const& contract
) noexcept {
    auto expected = findReferenceBootstrapContract(contract.packet);
    if (!expected.has_value() || !(expected.value() == contract)) {
        return false;
    }
    auto catalog = kP1001ReferencePacketCatalog.findByRequirement(contract.requirementKey);
    return catalog.has_value() && catalog->clientWirePacketId == contract.clientWirePacketId &&
        catalog->upstreamPacketSymbol == contract.upstreamPacketSymbol &&
        catalog->status == ReferenceCatalogStatus::ReferenceOnly;
}

[[nodiscard]] constexpr P1001SchemaDescriptor referenceBootstrapSchemaDescriptor(
    ReferenceBootstrapPacket packet
) noexcept {
    auto contract = findReferenceBootstrapContract(packet);
    if (!contract.has_value()) {
        return {};
    }
    BootstrapRequirement requirement{};
    for (auto const& candidate : kP1001BootstrapRequirements) {
        if (candidate.key == contract->requirementKey) {
            requirement = candidate;
            break;
        }
    }
    return {
        kSchemaFingerprintFormatVersion,
        SchemaScope::TopLevelOnly,
        kP1001Target,
        requirement,
        kP1001Protocol,
        contract->requirementKey.direction,
        contract->clientWirePacketId,
        {"sandertv/gophertunnel", kReferenceBootstrapSource.p1001Revision},
        contract->fields,
    };
}

[[nodiscard]] constexpr CatalogBoundSchemaDescriptor referenceBootstrapCatalogBoundDescriptor(
    ReferenceBootstrapPacket packet
) noexcept {
    return {kCatalogBoundSchemaFingerprintFormatVersion, referenceBootstrapSchemaDescriptor(packet)};
}

[[nodiscard]] constexpr CatalogBoundSchemaDescriptor
requestNetworkSettingsCatalogBoundDescriptor() noexcept {
    return referenceBootstrapCatalogBoundDescriptor(
        ReferenceBootstrapPacket::RequestNetworkSettings);
}

[[nodiscard]] constexpr CatalogBoundSchemaDescriptor
networkSettingsCatalogBoundDescriptor() noexcept {
    return referenceBootstrapCatalogBoundDescriptor(ReferenceBootstrapPacket::NetworkSettings);
}

[[nodiscard]] constexpr CatalogBoundSchemaDescriptor playStatusCatalogBoundDescriptor() noexcept {
    return referenceBootstrapCatalogBoundDescriptor(ReferenceBootstrapPacket::PlayStatus);
}

struct ReferenceBootstrapCodecReport {
    ReferenceBootstrapCodecStatus status{ReferenceBootstrapCodecStatus::InvalidLength};
    std::size_t consumed{};
    std::size_t written{};

    [[nodiscard]] constexpr bool valid() const noexcept {
        return status == ReferenceBootstrapCodecStatus::Success &&
            (consumed != 0 || written != 0);
    }
};

struct ReferenceBootstrapEncodeResult {
    ReferenceBootstrapCodecReport report{};
    std::optional<ReferenceBootstrapCodecTrust> trust{};

    [[nodiscard]] constexpr bool valid() const noexcept {
        return report.valid() && report.written != 0 &&
            trust == ReferenceBootstrapCodecTrust::ReferenceOnly;
    }
};

struct RequestNetworkSettingsBody {
    std::int32_t clientProtocol{};
    constexpr bool operator==(RequestNetworkSettingsBody const&) const = default;
};

struct NetworkSettingsBody {
    std::uint16_t threshold{};
    std::uint16_t algorithm{};
    bool throttle{};
    std::uint8_t throttleThreshold{};
    float scalar{};

    constexpr bool operator==(NetworkSettingsBody const&) const = default;
};

struct PlayStatusBody {
    std::int32_t status{};
    constexpr bool operator==(PlayStatusBody const&) const = default;
};

template <typename Body>
struct ReferenceBootstrapDecodeResult {
    ReferenceBootstrapCodecReport report{};
    std::optional<ReferenceBootstrapCodecTrust> trust{};
    std::optional<Body> value{};

    [[nodiscard]] constexpr bool valid() const noexcept {
        return report.valid() && report.written == 0 &&
            trust == ReferenceBootstrapCodecTrust::ReferenceOnly && value.has_value();
    }
};

namespace reference_bootstrap_codec_detail {

[[nodiscard]] constexpr bool validProtocol(std::int32_t value) noexcept {
    return value == kCanonicalProtocol || value == kP1001Protocol;
}

[[nodiscard]] constexpr bool validAlgorithm(std::uint16_t value) noexcept {
    return value == 0 || value == 1 || value == UINT16_MAX;
}

[[nodiscard]] inline bool validScalar(float value) noexcept { return std::isfinite(value); }

[[nodiscard]] constexpr bool validStatus(std::int32_t value) noexcept {
    return value >= 0 && value <= 9;
}

[[nodiscard]] constexpr std::uint16_t readU16Le(std::span<std::uint8_t const> input,
                                                std::size_t offset) noexcept {
    return static_cast<std::uint16_t>(input[offset]) |
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(input[offset + 1]) << 8);
}

[[nodiscard]] constexpr std::uint32_t readU32Le(std::span<std::uint8_t const> input,
                                                std::size_t offset) noexcept {
    return static_cast<std::uint32_t>(input[offset]) |
        (static_cast<std::uint32_t>(input[offset + 1]) << 8) |
        (static_cast<std::uint32_t>(input[offset + 2]) << 16) |
        (static_cast<std::uint32_t>(input[offset + 3]) << 24);
}

[[nodiscard]] constexpr std::int32_t readI32Be(std::span<std::uint8_t const> input) noexcept {
    auto value = (static_cast<std::uint32_t>(input[0]) << 24) |
        (static_cast<std::uint32_t>(input[1]) << 16) |
        (static_cast<std::uint32_t>(input[2]) << 8) |
        static_cast<std::uint32_t>(input[3]);
    return std::bit_cast<std::int32_t>(value);
}

constexpr void writeU16Le(std::span<std::uint8_t> output, std::size_t offset,
                          std::uint16_t value) noexcept {
    output[offset] = static_cast<std::uint8_t>(value);
    output[offset + 1] = static_cast<std::uint8_t>(value >> 8);
}

constexpr void writeU32Le(std::span<std::uint8_t> output, std::size_t offset,
                          std::uint32_t value) noexcept {
    output[offset] = static_cast<std::uint8_t>(value);
    output[offset + 1] = static_cast<std::uint8_t>(value >> 8);
    output[offset + 2] = static_cast<std::uint8_t>(value >> 16);
    output[offset + 3] = static_cast<std::uint8_t>(value >> 24);
}

constexpr void writeI32Be(std::span<std::uint8_t> output, std::int32_t value) noexcept {
    auto bits = std::bit_cast<std::uint32_t>(value);
    output[0] = static_cast<std::uint8_t>(bits >> 24);
    output[1] = static_cast<std::uint8_t>(bits >> 16);
    output[2] = static_cast<std::uint8_t>(bits >> 8);
    output[3] = static_cast<std::uint8_t>(bits);
}

[[nodiscard]] constexpr ReferenceBootstrapEncodeResult failure(
    ReferenceBootstrapCodecStatus status
) noexcept {
    return {{status, 0, 0}, std::nullopt};
}

[[nodiscard]] constexpr ReferenceBootstrapEncodeResult success(std::size_t count) noexcept {
    return {{ReferenceBootstrapCodecStatus::Success, 0, count},
            ReferenceBootstrapCodecTrust::ReferenceOnly};
}

} // namespace reference_bootstrap_codec_detail

[[nodiscard]] inline ReferenceBootstrapEncodeResult encodeRequestNetworkSettingsBody(
    RequestNetworkSettingsBody const& body, std::span<std::uint8_t> output
) noexcept {
    using namespace reference_bootstrap_codec_detail;
    if (!validProtocol(body.clientProtocol)) {
        return failure(ReferenceBootstrapCodecStatus::InvalidProtocol);
    }
    if (output.size() < 4) {
        return failure(ReferenceBootstrapCodecStatus::OutputTooSmall);
    }
    std::array<std::uint8_t, 4> encoded{};
    writeI32Be(encoded, body.clientProtocol);
    std::copy(encoded.begin(), encoded.end(), output.begin());
    return success(encoded.size());
}

[[nodiscard]] inline ReferenceBootstrapDecodeResult<RequestNetworkSettingsBody>
decodeRequestNetworkSettingsBody(std::span<std::uint8_t const> input) noexcept {
    using namespace reference_bootstrap_codec_detail;
    if (input.size() != 4) {
        return {{ReferenceBootstrapCodecStatus::InvalidLength, 0, 0}, {}, {}};
    }
    RequestNetworkSettingsBody body{readI32Be(input)};
    if (!validProtocol(body.clientProtocol)) {
        return {{ReferenceBootstrapCodecStatus::InvalidProtocol, 0, 0}, {}, {}};
    }
    return {{ReferenceBootstrapCodecStatus::Success, input.size(), 0},
            ReferenceBootstrapCodecTrust::ReferenceOnly, body};
}

[[nodiscard]] inline ReferenceBootstrapEncodeResult encodeNetworkSettingsBody(
    NetworkSettingsBody const& body, std::span<std::uint8_t> output
) noexcept {
    using namespace reference_bootstrap_codec_detail;
    if (!validAlgorithm(body.algorithm)) {
        return failure(ReferenceBootstrapCodecStatus::InvalidCompressionAlgorithm);
    }
    if (!validScalar(body.scalar)) {
        return failure(ReferenceBootstrapCodecStatus::InvalidFloat);
    }
    if (output.size() < 10) {
        return failure(ReferenceBootstrapCodecStatus::OutputTooSmall);
    }
    std::array<std::uint8_t, 10> encoded{};
    writeU16Le(encoded, 0, body.threshold);
    writeU16Le(encoded, 2, body.algorithm);
    encoded[4] = body.throttle ? 1 : 0;
    encoded[5] = body.throttleThreshold;
    writeU32Le(encoded, 6, std::bit_cast<std::uint32_t>(body.scalar));
    std::copy(encoded.begin(), encoded.end(), output.begin());
    return success(encoded.size());
}

[[nodiscard]] inline ReferenceBootstrapDecodeResult<NetworkSettingsBody>
decodeNetworkSettingsBody(std::span<std::uint8_t const> input) noexcept {
    using namespace reference_bootstrap_codec_detail;
    if (input.size() != 10) {
        return {{ReferenceBootstrapCodecStatus::InvalidLength, 0, 0}, {}, {}};
    }
    if (input[4] > 1) {
        return {{ReferenceBootstrapCodecStatus::InvalidBoolean, 0, 0}, {}, {}};
    }
    NetworkSettingsBody body{
        readU16Le(input, 0),
        readU16Le(input, 2),
        input[4] == 1,
        input[5],
        std::bit_cast<float>(readU32Le(input, 6)),
    };
    if (!validAlgorithm(body.algorithm)) {
        return {{ReferenceBootstrapCodecStatus::InvalidCompressionAlgorithm, 0, 0}, {}, {}};
    }
    if (!validScalar(body.scalar)) {
        return {{ReferenceBootstrapCodecStatus::InvalidFloat, 0, 0}, {}, {}};
    }
    return {{ReferenceBootstrapCodecStatus::Success, input.size(), 0},
            ReferenceBootstrapCodecTrust::ReferenceOnly, body};
}

[[nodiscard]] inline ReferenceBootstrapEncodeResult encodePlayStatusBody(
    PlayStatusBody const& body, std::span<std::uint8_t> output
) noexcept {
    using namespace reference_bootstrap_codec_detail;
    if (!validStatus(body.status)) {
        return failure(ReferenceBootstrapCodecStatus::InvalidPlayStatus);
    }
    if (output.size() < 4) {
        return failure(ReferenceBootstrapCodecStatus::OutputTooSmall);
    }
    std::array<std::uint8_t, 4> encoded{};
    writeI32Be(encoded, body.status);
    std::copy(encoded.begin(), encoded.end(), output.begin());
    return success(encoded.size());
}

[[nodiscard]] inline ReferenceBootstrapDecodeResult<PlayStatusBody>
decodePlayStatusBody(std::span<std::uint8_t const> input) noexcept {
    using namespace reference_bootstrap_codec_detail;
    if (input.size() != 4) {
        return {{ReferenceBootstrapCodecStatus::InvalidLength, 0, 0}, {}, {}};
    }
    PlayStatusBody body{readI32Be(input)};
    if (!validStatus(body.status)) {
        return {{ReferenceBootstrapCodecStatus::InvalidPlayStatus, 0, 0}, {}, {}};
    }
    return {{ReferenceBootstrapCodecStatus::Success, input.size(), 0},
            ReferenceBootstrapCodecTrust::ReferenceOnly, body};
}

[[nodiscard]] inline ReferenceBootstrapEncodeResult convertRequestNetworkSettings1001To975Body(
    std::span<std::uint8_t const> input, std::span<std::uint8_t> output
) noexcept {
    auto decoded = decodeRequestNetworkSettingsBody(input);
    if (!decoded.valid() || decoded.value->clientProtocol != kP1001Protocol) {
        return reference_bootstrap_codec_detail::failure(
            decoded.valid() ? ReferenceBootstrapCodecStatus::InvalidProtocol : decoded.report.status);
    }
    auto encoded = encodeRequestNetworkSettingsBody({kCanonicalProtocol}, output);
    if (encoded.valid()) {
        encoded.report.consumed = input.size();
    }
    return encoded;
}

[[nodiscard]] inline ReferenceBootstrapEncodeResult convertNetworkSettings975To1001Body(
    std::span<std::uint8_t const> input, std::span<std::uint8_t> output
) noexcept {
    auto decoded = decodeNetworkSettingsBody(input);
    if (!decoded.valid()) {
        return reference_bootstrap_codec_detail::failure(decoded.report.status);
    }
    auto encoded = encodeNetworkSettingsBody(decoded.value.value(), output);
    if (encoded.valid()) {
        encoded.report.consumed = input.size();
    }
    return encoded;
}

[[nodiscard]] inline ReferenceBootstrapEncodeResult convertPlayStatus975To1001Body(
    std::span<std::uint8_t const> input, std::span<std::uint8_t> output
) noexcept {
    auto decoded = decodePlayStatusBody(input);
    if (!decoded.valid()) {
        return reference_bootstrap_codec_detail::failure(decoded.report.status);
    }
    auto encoded = encodePlayStatusBody(decoded.value.value(), output);
    if (encoded.valid()) {
        encoded.report.consumed = input.size();
    }
    return encoded;
}

static_assert(validReferenceBootstrapSource(kReferenceBootstrapSource));
static_assert(validReferenceBootstrapContracts(kReferenceBootstrapContracts));
static_assert(kReferenceBootstrapContracts[0].bodyLength == 4);
static_assert(kReferenceBootstrapContracts[1].bodyLength == 10);
static_assert(kReferenceBootstrapContracts[2].bodyLength == 4);

} // namespace magicstar::packet_adapters
