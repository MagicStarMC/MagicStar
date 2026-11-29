#pragma once

#include "MagicStar/PacketAdapters/Common/CatalogBoundSchemaFingerprint.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

namespace magicstar::packet_adapters {

enum class ReferenceBootstrapPacket : std::uint8_t {
    RequestNetworkSettings,
    NetworkSettings,
    PlayStatus,
    ResourcePackChunkRequest,
    ResourcePackClientResponse,
};

enum class ReferenceBootstrapCodecStatus : std::uint8_t {
    Success,
    InvalidLength,
    InvalidProtocol,
    InvalidCompressionAlgorithm,
    InvalidBoolean,
    InvalidFloat,
    InvalidPlayStatus,
    InvalidVarUInt,
    InvalidStringLength,
    InvalidChunkIndex,
    InvalidResourcePackResponse,
    WorkspaceTooSmall,
    ScratchTooSmall,
    AliasingNotAllowed,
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
    std::string_view resourcePackChunkRequestPath;
    std::string_view resourcePackClientResponsePath;
    std::string_view licenseSpdx;

    constexpr bool operator==(ReferenceBootstrapSource const&) const = default;
};

struct ReferenceBootstrapContract {
    ReferenceBootstrapPacket packet;
    AdapterKey requirementKey;
    PacketId clientWirePacketId;
    std::string_view upstreamPacketSymbol;
    std::optional<std::size_t> exactBodyLength;
    std::span<SchemaFieldDescriptor const> canonicalFields;
    std::span<SchemaFieldDescriptor const> clientFields;

    constexpr bool operator==(ReferenceBootstrapContract const& other) const noexcept {
        if (packet != other.packet || requirementKey != other.requirementKey ||
            clientWirePacketId != other.clientWirePacketId ||
            upstreamPacketSymbol != other.upstreamPacketSymbol ||
            exactBodyLength != other.exactBodyLength ||
            canonicalFields.size() != other.canonicalFields.size() ||
            clientFields.size() != other.clientFields.size()) {
            return false;
        }
        for (auto const pair : {std::pair{canonicalFields, other.canonicalFields},
                                std::pair{clientFields, other.clientFields}}) {
            for (std::size_t index = 0; index < pair.first.size(); ++index) {
                auto const& left = pair.first[index];
                auto const& right = pair.second[index];
                if (left.ordinal != right.ordinal || left.wireType != right.wireType ||
                    left.cardinality != right.cardinality ||
                    left.conditionTag != right.conditionTag ||
                    left.nestedSchemaTag != right.nestedSchemaTag ||
                    left.enumDomainTag != right.enumDomainTag) {
                    return false;
                }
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
    "minecraft/protocol/packet/resource_pack_chunk_request.go",
    "minecraft/protocol/packet/resource_pack_client_response.go",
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

inline constexpr std::array<SchemaFieldDescriptor, 2> kResourcePackChunkRequest975Fields{{
    {1, SchemaWireType::VarUIntLengthUtf8, FieldCardinality::Required, {}, {}, {}},
    {2, SchemaWireType::UInt32LittleEndian, FieldCardinality::Required, {}, {}, {}},
}};

inline constexpr std::array<SchemaFieldDescriptor, 2> kResourcePackChunkRequest1001Fields{{
    {1, SchemaWireType::VarUIntLengthUtf8, FieldCardinality::Required, {}, {}, {}},
    {2, SchemaWireType::Int32LittleEndian, FieldCardinality::Required, {}, {}, {}},
}};

inline constexpr std::array<SchemaFieldDescriptor, 3> kResourcePackClientResponseFields{{
    {1, SchemaWireType::UInt8, FieldCardinality::Required, {}, {},
     "resource_pack_response.1_4"},
    {2, SchemaWireType::UInt16LittleEndian, FieldCardinality::Required, {}, {}, {}},
    {3, SchemaWireType::VarUIntLengthUtf8, FieldCardinality::Repeated, {}, {}, {}},
}};

inline constexpr std::array<ReferenceBootstrapContract, 5> kReferenceBootstrapContracts{{
    {ReferenceBootstrapPacket::RequestNetworkSettings,
     {PacketDirection::ClientToServer, {1001, 975}, 193}, 193,
     "IDRequestNetworkSettings", 4, kRequestNetworkSettingsFields, kRequestNetworkSettingsFields},
    {ReferenceBootstrapPacket::NetworkSettings,
     {PacketDirection::ServerToClient, {975, 1001}, 143}, 143,
     "IDNetworkSettings", 10, kNetworkSettingsFields, kNetworkSettingsFields},
    {ReferenceBootstrapPacket::PlayStatus,
     {PacketDirection::ServerToClient, {975, 1001}, 2}, 2,
     "IDPlayStatus", 4, kPlayStatusFields, kPlayStatusFields},
    {ReferenceBootstrapPacket::ResourcePackChunkRequest,
     {PacketDirection::ClientToServer, {1001, 975}, 84}, 84,
     "IDResourcePackChunkRequest", std::nullopt, kResourcePackChunkRequest975Fields,
     kResourcePackChunkRequest1001Fields},
    {ReferenceBootstrapPacket::ResourcePackClientResponse,
     {PacketDirection::ClientToServer, {1001, 975}, 8}, 8,
     "IDResourcePackClientResponse", std::nullopt, kResourcePackClientResponseFields,
     kResourcePackClientResponseFields},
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
        contract->clientFields,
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

[[nodiscard]] constexpr CatalogBoundSchemaDescriptor
resourcePackChunkRequestCatalogBoundDescriptor() noexcept {
    return referenceBootstrapCatalogBoundDescriptor(
        ReferenceBootstrapPacket::ResourcePackChunkRequest);
}

[[nodiscard]] constexpr CatalogBoundSchemaDescriptor
resourcePackClientResponseCatalogBoundDescriptor() noexcept {
    return referenceBootstrapCatalogBoundDescriptor(
        ReferenceBootstrapPacket::ResourcePackClientResponse);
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

struct ResourcePackChunkRequest975Body {
    std::string_view packId;
    std::uint32_t chunkIndex{};

    constexpr bool operator==(ResourcePackChunkRequest975Body const&) const = default;
};

struct ResourcePackChunkRequest1001Body {
    std::string_view packId;
    std::int32_t chunkIndex{};

    constexpr bool operator==(ResourcePackChunkRequest1001Body const&) const = default;
};

struct ResourcePackClientResponseBody {
    std::uint8_t response{};
    std::span<std::string_view const> packIds;

    constexpr bool operator==(ResourcePackClientResponseBody const& other) const noexcept {
        if (response != other.response || packIds.size() != other.packIds.size()) {
            return false;
        }
        for (std::size_t index = 0; index < packIds.size(); ++index) {
            if (packIds[index] != other.packIds[index]) {
                return false;
            }
        }
        return true;
    }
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

[[nodiscard]] constexpr bool validResourcePackResponse(std::uint8_t value) noexcept {
    return value >= 1 && value <= 4;
}

struct VarUInt32 {
    std::uint32_t value{};
    std::size_t size{};
};

[[nodiscard]] constexpr std::size_t varUInt32Size(std::uint32_t value) noexcept {
    std::size_t size = 1;
    while (value >= 0x80) {
        value >>= 7;
        ++size;
    }
    return size;
}

[[nodiscard]] constexpr std::optional<VarUInt32> readCanonicalVarUInt32(
    std::span<std::uint8_t const> input
) noexcept {
    std::uint32_t value = 0;
    for (std::size_t index = 0; index < 5 && index < input.size(); ++index) {
        auto const byte = input[index];
        if (index == 4 && (byte & 0xf0) != 0) {
            return std::nullopt;
        }
        value |= static_cast<std::uint32_t>(byte & 0x7f) << (index * 7);
        if ((byte & 0x80) == 0) {
            auto const size = index + 1;
            if (varUInt32Size(value) != size) {
                return std::nullopt;
            }
            return VarUInt32{value, size};
        }
    }
    return std::nullopt;
}

constexpr std::size_t writeVarUInt32(std::span<std::uint8_t> output,
                                     std::uint32_t value) noexcept {
    std::size_t index = 0;
    do {
        auto byte = static_cast<std::uint8_t>(value & 0x7f);
        value >>= 7;
        if (value != 0) {
            byte |= 0x80;
        }
        output[index++] = byte;
    } while (value != 0);
    return index;
}

[[nodiscard]] constexpr std::optional<std::size_t> resourcePackBodyLength(
    std::size_t packIdLength
) noexcept {
    if (packIdLength > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    auto const prefixLength = varUInt32Size(static_cast<std::uint32_t>(packIdLength));
    if (packIdLength > std::numeric_limits<std::size_t>::max() - prefixLength - 4) {
        return std::nullopt;
    }
    return prefixLength + packIdLength + 4;
}

struct ResourcePackClientResponseValidation {
    ReferenceBootstrapCodecStatus status{ReferenceBootstrapCodecStatus::InvalidLength};
    std::uint8_t response{};
    std::uint16_t count{};
};

[[nodiscard]] constexpr ResourcePackClientResponseValidation
validateResourcePackClientResponseBody(std::span<std::uint8_t const> input) noexcept {
    if (input.size() < 3) {
        return {};
    }
    auto const response = input[0];
    if (!validResourcePackResponse(response)) {
        return {ReferenceBootstrapCodecStatus::InvalidResourcePackResponse, response, 0};
    }
    auto const count = static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(input[1]) |
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(input[2]) << 8));
    std::size_t offset = 3;
    for (std::uint32_t index = 0; index < count; ++index) {
        auto const length = readCanonicalVarUInt32(input.subspan(offset));
        if (!length.has_value()) {
            return {ReferenceBootstrapCodecStatus::InvalidVarUInt, response, count};
        }
        if (length->size > input.size() - offset) {
            return {ReferenceBootstrapCodecStatus::InvalidLength, response, count};
        }
        offset += length->size;
        if (length->value > input.size() - offset) {
            return {ReferenceBootstrapCodecStatus::InvalidLength, response, count};
        }
        offset += length->value;
    }
    if (offset != input.size()) {
        return {ReferenceBootstrapCodecStatus::InvalidLength, response, count};
    }
    return {ReferenceBootstrapCodecStatus::Success, response, count};
}

struct AddressRange {
    std::uintptr_t begin{};
    std::uintptr_t end{};
};

[[nodiscard]] inline std::optional<AddressRange> checkedAddressRange(
    void const* data, std::size_t size
) noexcept {
    if (size == 0) {
        return AddressRange{};
    }
    if (data == nullptr) {
        return std::nullopt;
    }
    auto const begin = reinterpret_cast<std::uintptr_t>(data);
    if (size > std::numeric_limits<std::uintptr_t>::max() - begin) {
        return std::nullopt;
    }
    return AddressRange{begin, begin + size};
}

[[nodiscard]] constexpr bool addressRangesOverlap(AddressRange left, AddressRange right) noexcept {
    return left.begin < right.end && right.begin < left.end;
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

[[nodiscard]] inline ReferenceBootstrapEncodeResult encodeResourcePackChunkRequest975Body(
    ResourcePackChunkRequest975Body const& body, std::span<std::uint8_t> output
) noexcept {
    using namespace reference_bootstrap_codec_detail;
    auto const bodyLength = resourcePackBodyLength(body.packId.size());
    if (!bodyLength.has_value()) {
        return failure(ReferenceBootstrapCodecStatus::InvalidStringLength);
    }
    if (output.size() < bodyLength.value()) {
        return failure(ReferenceBootstrapCodecStatus::OutputTooSmall);
    }

    std::array<std::uint8_t, 5> prefix{};
    auto const prefixLength = writeVarUInt32(prefix, static_cast<std::uint32_t>(body.packId.size()));
    if (!body.packId.empty()) {
        std::memmove(output.data() + prefixLength, body.packId.data(), body.packId.size());
    }
    std::copy_n(prefix.begin(), prefixLength, output.begin());
    writeU32Le(output, prefixLength + body.packId.size(), body.chunkIndex);
    return success(bodyLength.value());
}

[[nodiscard]] inline ReferenceBootstrapDecodeResult<ResourcePackChunkRequest975Body>
decodeResourcePackChunkRequest975Body(std::span<std::uint8_t const> input) noexcept {
    using namespace reference_bootstrap_codec_detail;
    auto const length = readCanonicalVarUInt32(input);
    if (!length.has_value()) {
        return {{ReferenceBootstrapCodecStatus::InvalidVarUInt, 0, 0}, {}, {}};
    }
    auto const bodyLength = resourcePackBodyLength(length->value);
    if (!bodyLength.has_value() || input.size() != bodyLength.value()) {
        return {{ReferenceBootstrapCodecStatus::InvalidLength, 0, 0}, {}, {}};
    }
    auto const packOffset = length->size;
    auto const indexOffset = packOffset + length->value;
    ResourcePackChunkRequest975Body body{
        {reinterpret_cast<char const*>(input.data() + packOffset), length->value},
        readU32Le(input, indexOffset),
    };
    return {{ReferenceBootstrapCodecStatus::Success, input.size(), 0},
            ReferenceBootstrapCodecTrust::ReferenceOnly, body};
}

[[nodiscard]] inline ReferenceBootstrapEncodeResult encodeResourcePackChunkRequest1001Body(
    ResourcePackChunkRequest1001Body const& body, std::span<std::uint8_t> output
) noexcept {
    using namespace reference_bootstrap_codec_detail;
    if (body.chunkIndex < 0) {
        return failure(ReferenceBootstrapCodecStatus::InvalidChunkIndex);
    }
    auto const bodyLength = resourcePackBodyLength(body.packId.size());
    if (!bodyLength.has_value()) {
        return failure(ReferenceBootstrapCodecStatus::InvalidStringLength);
    }
    if (output.size() < bodyLength.value()) {
        return failure(ReferenceBootstrapCodecStatus::OutputTooSmall);
    }

    std::array<std::uint8_t, 5> prefix{};
    auto const prefixLength = writeVarUInt32(prefix, static_cast<std::uint32_t>(body.packId.size()));
    if (!body.packId.empty()) {
        std::memmove(output.data() + prefixLength, body.packId.data(), body.packId.size());
    }
    std::copy_n(prefix.begin(), prefixLength, output.begin());
    writeU32Le(output, prefixLength + body.packId.size(),
               static_cast<std::uint32_t>(body.chunkIndex));
    return success(bodyLength.value());
}

[[nodiscard]] inline ReferenceBootstrapDecodeResult<ResourcePackChunkRequest1001Body>
decodeResourcePackChunkRequest1001Body(std::span<std::uint8_t const> input) noexcept {
    using namespace reference_bootstrap_codec_detail;
    auto const length = readCanonicalVarUInt32(input);
    if (!length.has_value()) {
        return {{ReferenceBootstrapCodecStatus::InvalidVarUInt, 0, 0}, {}, {}};
    }
    auto const bodyLength = resourcePackBodyLength(length->value);
    if (!bodyLength.has_value() || input.size() != bodyLength.value()) {
        return {{ReferenceBootstrapCodecStatus::InvalidLength, 0, 0}, {}, {}};
    }
    auto const packOffset = length->size;
    auto const indexOffset = packOffset + length->value;
    auto const chunkIndex = std::bit_cast<std::int32_t>(readU32Le(input, indexOffset));
    if (chunkIndex < 0) {
        return {{ReferenceBootstrapCodecStatus::InvalidChunkIndex, 0, 0}, {}, {}};
    }
    ResourcePackChunkRequest1001Body body{
        {reinterpret_cast<char const*>(input.data() + packOffset), length->value},
        chunkIndex,
    };
    return {{ReferenceBootstrapCodecStatus::Success, input.size(), 0},
            ReferenceBootstrapCodecTrust::ReferenceOnly, body};
}

[[nodiscard]] inline ReferenceBootstrapDecodeResult<ResourcePackClientResponseBody>
decodeResourcePackClientResponseBody(
    std::span<std::uint8_t const> input, std::span<std::string_view> workspace
) noexcept {
    using namespace reference_bootstrap_codec_detail;
    auto const validation = validateResourcePackClientResponseBody(input);
    if (validation.status != ReferenceBootstrapCodecStatus::Success) {
        return {{validation.status, 0, 0}, {}, {}};
    }
    if (workspace.size() < validation.count) {
        return {{ReferenceBootstrapCodecStatus::WorkspaceTooSmall, 0, 0}, {}, {}};
    }

    std::size_t offset = 3;
    for (std::uint32_t index = 0; index < validation.count; ++index) {
        auto const length = readCanonicalVarUInt32(input.subspan(offset)).value();
        offset += length.size;
        workspace[index] = {
            reinterpret_cast<char const*>(input.data() + offset), length.value};
        offset += length.value;
    }
    ResourcePackClientResponseBody body{
        validation.response,
        {workspace.data(), validation.count},
    };
    return {{ReferenceBootstrapCodecStatus::Success, input.size(), 0},
            ReferenceBootstrapCodecTrust::ReferenceOnly, body};
}

[[nodiscard]] inline ReferenceBootstrapEncodeResult encodeResourcePackClientResponseBody(
    ResourcePackClientResponseBody const& body, std::span<std::uint8_t> output,
    std::span<std::uint8_t> scratch
) noexcept {
    using namespace reference_bootstrap_codec_detail;
    if (!validResourcePackResponse(body.response)) {
        return failure(ReferenceBootstrapCodecStatus::InvalidResourcePackResponse);
    }
    if (body.packIds.size() > std::numeric_limits<std::uint16_t>::max()) {
        return failure(ReferenceBootstrapCodecStatus::InvalidLength);
    }

    std::size_t bodyLength = 3;
    for (auto const packId : body.packIds) {
        if (packId.size() > std::numeric_limits<std::uint32_t>::max()) {
            return failure(ReferenceBootstrapCodecStatus::InvalidStringLength);
        }
        auto const prefixLength = varUInt32Size(static_cast<std::uint32_t>(packId.size()));
        if (prefixLength > std::numeric_limits<std::size_t>::max() - bodyLength ||
            packId.size() > std::numeric_limits<std::size_t>::max() -
                bodyLength - prefixLength) {
            return failure(ReferenceBootstrapCodecStatus::InvalidLength);
        }
        bodyLength += prefixLength + packId.size();
    }
    if (output.size() < bodyLength) {
        return failure(ReferenceBootstrapCodecStatus::OutputTooSmall);
    }
    if (scratch.size() < bodyLength) {
        return failure(ReferenceBootstrapCodecStatus::ScratchTooSmall);
    }

    auto const outputRange = checkedAddressRange(output.data(), bodyLength);
    auto const scratchRange = checkedAddressRange(scratch.data(), bodyLength);
    if (!outputRange.has_value() || !scratchRange.has_value() ||
        addressRangesOverlap(outputRange.value(), scratchRange.value())) {
        return failure(ReferenceBootstrapCodecStatus::AliasingNotAllowed);
    }
    for (auto const packId : body.packIds) {
        auto const inputRange = checkedAddressRange(packId.data(), packId.size());
        if (!inputRange.has_value() ||
            addressRangesOverlap(inputRange.value(), scratchRange.value())) {
            return failure(ReferenceBootstrapCodecStatus::AliasingNotAllowed);
        }
    }

    scratch[0] = body.response;
    writeU16Le(scratch, 1, static_cast<std::uint16_t>(body.packIds.size()));
    std::size_t offset = 3;
    for (auto const packId : body.packIds) {
        offset += writeVarUInt32(
            scratch.subspan(offset), static_cast<std::uint32_t>(packId.size()));
        if (!packId.empty()) {
            std::memmove(scratch.data() + offset, packId.data(), packId.size());
        }
        offset += packId.size();
    }
    std::memmove(output.data(), scratch.data(), bodyLength);
    return success(bodyLength);
}

[[nodiscard]] inline ReferenceBootstrapEncodeResult
convertResourcePackClientResponse1001To975Body(
    std::span<std::uint8_t const> input, std::span<std::uint8_t> output
) noexcept {
    using namespace reference_bootstrap_codec_detail;
    auto const validation = validateResourcePackClientResponseBody(input);
    if (validation.status != ReferenceBootstrapCodecStatus::Success) {
        return failure(validation.status);
    }
    if (output.size() < input.size()) {
        return failure(ReferenceBootstrapCodecStatus::OutputTooSmall);
    }
    std::memmove(output.data(), input.data(), input.size());
    auto result = success(input.size());
    result.report.consumed = input.size();
    return result;
}

[[nodiscard]] inline ReferenceBootstrapEncodeResult
convertResourcePackChunkRequest1001To975Body(
    std::span<std::uint8_t const> input, std::span<std::uint8_t> output
) noexcept {
    auto const decoded = decodeResourcePackChunkRequest1001Body(input);
    if (!decoded.valid()) {
        return reference_bootstrap_codec_detail::failure(decoded.report.status);
    }
    auto encoded = encodeResourcePackChunkRequest975Body(
        {decoded.value->packId, static_cast<std::uint32_t>(decoded.value->chunkIndex)}, output);
    if (encoded.valid()) {
        encoded.report.consumed = input.size();
    }
    return encoded;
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
static_assert(kReferenceBootstrapContracts[0].exactBodyLength == 4);
static_assert(kReferenceBootstrapContracts[1].exactBodyLength == 10);
static_assert(kReferenceBootstrapContracts[2].exactBodyLength == 4);
static_assert(!kReferenceBootstrapContracts[3].exactBodyLength.has_value());
static_assert(!kReferenceBootstrapContracts[4].exactBodyLength.has_value());
static_assert(kReferenceBootstrapContracts.size() == 5);
static_assert(kReferenceBootstrapContracts[4].packet ==
              ReferenceBootstrapPacket::ResourcePackClientResponse);
static_assert(kReferenceBootstrapContracts[4].clientWirePacketId == 8);
static_assert(validReferenceBootstrapContract(kReferenceBootstrapContracts[4]));

} // namespace magicstar::packet_adapters
