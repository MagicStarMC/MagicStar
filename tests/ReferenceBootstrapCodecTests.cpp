#include "MagicStar/PacketAdapters/ReferenceBootstrapCodec.h"
#include "MagicStar/PacketAdapters/TargetIdentityEvidence.h"
#include "MagicStar/ProtocolRegistry.h"

#include <array>
#include <bit>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

namespace magicstar::tests {

namespace {

using namespace packet_adapters;

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string{message});
    }
}

template <std::size_t Size>
void requireFilled(std::array<std::uint8_t, Size> const& bytes, std::uint8_t fill,
                   std::string_view message) {
    for (auto byte : bytes) {
        require(byte == fill, message);
    }
}

template <typename Result>
void requireFailure(Result const& result, ReferenceBootstrapCodecStatus status,
                    std::string_view message) {
    require(!result.valid(), message);
    require(result.report.status == status, message);
    require(result.report.consumed == 0 && result.report.written == 0, message);
    require(!result.trust.has_value(), message);
}

template <typename Body>
void requireDecodeFailure(ReferenceBootstrapDecodeResult<Body> const& result,
                          ReferenceBootstrapCodecStatus status, std::string_view message) {
    requireFailure(result, status, message);
    require(!result.value.has_value(), message);
}

void testSourceAndContracts() {
    require(kReferenceBootstrapSource.repository ==
                "https://github.com/Sandertv/gophertunnel",
            "source repository mismatch");
    require(kReferenceBootstrapSource.p975Version == "v1.56.0", "p975 tag mismatch");
    require(kReferenceBootstrapSource.p975Revision ==
                "2fcb63f75180dc8e107abb43a80875bd4e202ccf",
            "p975 revision mismatch");
    require(kReferenceBootstrapSource.p1001Revision ==
                "6353c49baf32edb06fb6af7a3c9c29baff9e2f6f",
            "p1001 revision mismatch");
    require(kReferenceBootstrapSource.requestNetworkSettingsPath ==
                "minecraft/protocol/packet/request_network_settings.go" &&
                kReferenceBootstrapSource.networkSettingsPath ==
                    "minecraft/protocol/packet/network_settings.go" &&
                kReferenceBootstrapSource.playStatusPath ==
                    "minecraft/protocol/packet/play_status.go" &&
                kReferenceBootstrapSource.resourcePackChunkRequestPath ==
                    "minecraft/protocol/packet/resource_pack_chunk_request.go",
            "schema path KAT mismatch");
    require(kReferenceBootstrapSource.licenseSpdx == "MIT", "license mismatch");
    require(validReferenceBootstrapSource(kReferenceBootstrapSource), "source rejected");
    auto changedSource = kReferenceBootstrapSource;
    changedSource.p975Revision = changedSource.p1001Revision;
    require(!validReferenceBootstrapSource(changedSource), "changed source accepted");

    require(validReferenceBootstrapContracts(kReferenceBootstrapContracts),
            "canonical contracts rejected");
    require(kReferenceBootstrapContracts.size() == 4, "contract count mismatch");
    constexpr std::array<ReferenceBootstrapPacket, 4> packets{{
        ReferenceBootstrapPacket::RequestNetworkSettings,
        ReferenceBootstrapPacket::NetworkSettings,
        ReferenceBootstrapPacket::PlayStatus,
        ReferenceBootstrapPacket::ResourcePackChunkRequest,
    }};
    constexpr std::array<PacketId, 4> packetIds{{193, 143, 2, 84}};
    constexpr std::array<std::optional<std::size_t>, 4> lengths{{4, 10, 4, std::nullopt}};
    constexpr std::array<std::size_t, 4> fieldCounts{{1, 5, 1, 2}};
    for (std::size_t index = 0; index < kReferenceBootstrapContracts.size(); ++index) {
        auto const& contract = kReferenceBootstrapContracts[index];
        require(contract.packet == packets[index] && contract.clientWirePacketId == packetIds[index]
                    && contract.exactBodyLength == lengths[index] &&
                    contract.canonicalFields.size() == fieldCounts[index] &&
                    contract.clientFields.size() == fieldCounts[index],
                "contract KAT mismatch");
        auto catalog = kP1001ReferencePacketCatalog.findByRequirement(contract.requirementKey);
        require(catalog.has_value() && catalog->clientWirePacketId == contract.clientWirePacketId &&
                    catalog->upstreamPacketSymbol == contract.upstreamPacketSymbol,
                "contract/catalog mismatch");
        require(findReferenceBootstrapContract(contract.packet) == contract,
                "packet lookup mismatch");
        require(findReferenceBootstrapContractByRequirement(contract.requirementKey) == contract,
                "requirement lookup mismatch");
        require(findReferenceBootstrapContractByWire(contract.requirementKey.direction,
                                                     contract.clientWirePacketId) == contract,
                "wire lookup mismatch");
    }
    require(kRequestNetworkSettingsFields[0].wireType == SchemaWireType::Int32BigEndian,
            "request field type mismatch");
    constexpr std::array<SchemaWireType, 5> networkTypes{{
        SchemaWireType::UInt16LittleEndian, SchemaWireType::UInt16LittleEndian,
        SchemaWireType::Bool8, SchemaWireType::UInt8, SchemaWireType::Float32LittleEndian,
    }};
    for (std::size_t index = 0; index < networkTypes.size(); ++index) {
        require(kNetworkSettingsFields[index].ordinal == index + 1 &&
                    kNetworkSettingsFields[index].wireType == networkTypes[index] &&
                    kNetworkSettingsFields[index].cardinality == FieldCardinality::Required,
                "network field KAT mismatch");
    }
    require(kPlayStatusFields[0].wireType == SchemaWireType::Int32BigEndian &&
                kPlayStatusFields[0].enumDomainTag == "play_status.0_9",
            "play status field mismatch");
    require(kResourcePackChunkRequest975Fields[0].wireType ==
                    SchemaWireType::VarUIntLengthUtf8 &&
                kResourcePackChunkRequest975Fields[1].wireType ==
                    SchemaWireType::UInt32LittleEndian &&
                kResourcePackChunkRequest1001Fields[0].wireType ==
                    SchemaWireType::VarUIntLengthUtf8 &&
                kResourcePackChunkRequest1001Fields[1].wireType ==
                    SchemaWireType::Int32LittleEndian,
            "resource pack request field mismatch");
    for (std::size_t index = 0; index < 3; ++index) {
        require(kReferenceBootstrapContracts[index].canonicalFields.data() ==
                        kReferenceBootstrapContracts[index].clientFields.data(),
                "unchanged contract split fields");
    }
    require(kReferenceBootstrapContracts[3].canonicalFields.data() ==
                    kResourcePackChunkRequest975Fields.data() &&
                kReferenceBootstrapContracts[3].clientFields.data() ==
                    kResourcePackChunkRequest1001Fields.data(),
            "resource pack dual fields mismatch");

    auto changedContracts = kReferenceBootstrapContracts;
    changedContracts[0].exactBodyLength = 5;
    require(!validReferenceBootstrapContracts(changedContracts), "changed contract accepted");
    require(!validReferenceBootstrapContracts(
                std::span<ReferenceBootstrapContract const>{kReferenceBootstrapContracts}.first(2)),
            "incomplete contracts accepted");
    require(!findReferenceBootstrapContract(static_cast<ReferenceBootstrapPacket>(99)).has_value(),
            "invalid packet lookup matched");
    require(!findReferenceBootstrapContractByRequirement(
                 {PacketDirection::ClientToServer, {1001, 975}, 999}).has_value(),
            "unknown requirement lookup matched");
    require(!findReferenceBootstrapContractByWire(PacketDirection::ServerToClient, 193).has_value(),
            "wrong-direction wire lookup matched");
}

void testDescriptorsAndFingerprints() {
    for (auto packet : {ReferenceBootstrapPacket::RequestNetworkSettings,
                        ReferenceBootstrapPacket::NetworkSettings,
                        ReferenceBootstrapPacket::PlayStatus,
                        ReferenceBootstrapPacket::ResourcePackChunkRequest}) {
        auto descriptor = referenceBootstrapCatalogBoundDescriptor(packet);
        auto contract = findReferenceBootstrapContract(packet);
        require(contract.has_value(), "descriptor contract missing");
        require(descriptor.formatVersion == kCatalogBoundSchemaFingerprintFormatVersion &&
                    descriptor.schema.fields.data() == contract->clientFields.data() &&
                    descriptor.schema.fields.size() == contract->clientFields.size(),
                "descriptor did not retain static fields span");
        require(descriptor.schema.provenance.sourceId == "sandertv/gophertunnel" &&
                    descriptor.schema.provenance.sourceRevision ==
                        kReferenceBootstrapSource.p1001Revision,
                "descriptor provenance mismatch");
        auto fingerprint = fingerprintCatalogBoundSchema(descriptor);
        require(fingerprint.valid(), "catalog-bound v2 fingerprint invalid");
        require(fingerprint.trust == CatalogBoundSchemaTrust::ReferenceOnly,
                "fingerprint trust promoted");
    }
    auto resourceDescriptor = resourcePackChunkRequestCatalogBoundDescriptor();
    require(resourceDescriptor.schema.fields.data() ==
                kResourcePackChunkRequest1001Fields.data() &&
                resourceDescriptor.schema.fields[1].wireType ==
                    SchemaWireType::Int32LittleEndian,
            "resource descriptor did not select p1001 fields");
}

void testRequestCodecAndConversion() {
    constexpr std::array<std::uint8_t, 4> p1001{{0x00, 0x00, 0x03, 0xe9}};
    constexpr std::array<std::uint8_t, 4> p975{{0x00, 0x00, 0x03, 0xcf}};
    for (auto const& sample : std::array<std::pair<std::int32_t, std::array<std::uint8_t, 4>>, 2>{{
             {1001, p1001}, {975, p975}}}) {
        auto decoded = decodeRequestNetworkSettingsBody(sample.second);
        require(decoded.valid() && decoded.value == RequestNetworkSettingsBody{sample.first},
                "request decode mismatch");
        require(decoded.report.consumed == sample.second.size() &&
                    decoded.report.written == 0,
                "request decode accounting mismatch");
        std::array<std::uint8_t, 4> encoded{};
        auto result = encodeRequestNetworkSettingsBody({sample.first}, encoded);
        require(result.valid() && encoded == sample.second, "request encode mismatch");
        require(result.report.consumed == 0 && result.report.written == encoded.size(),
                "request encode accounting mismatch");
    }
    std::array<std::uint8_t, 4> converted{};
    auto conversion = convertRequestNetworkSettings1001To975Body(p1001, converted);
    require(conversion.valid() && converted == p975, "request conversion KAT mismatch");
    require(conversion.report.consumed == p1001.size() &&
                conversion.report.written == converted.size(),
            "request conversion accounting mismatch");
    auto inPlaceRequest = p1001;
    auto inPlaceRequestResult = convertRequestNetworkSettings1001To975Body(
        std::span<std::uint8_t const>{inPlaceRequest}, inPlaceRequest);
    require(inPlaceRequestResult.valid() && inPlaceRequest == p975,
            "in-place request conversion mismatch");

    for (std::size_t length : {std::size_t{0}, std::size_t{3}, std::size_t{5}}) {
        std::array<std::uint8_t, 5> bytes{{0, 0, 3, 0xe9, 0xaa}};
        requireDecodeFailure(decodeRequestNetworkSettingsBody(
                                 std::span<std::uint8_t const>{bytes}.first(length)),
                             ReferenceBootstrapCodecStatus::InvalidLength,
                             "bad request length accepted");
    }
    constexpr std::array<std::uint8_t, 4> invalidProtocol{{0, 0, 0, 1}};
    requireDecodeFailure(decodeRequestNetworkSettingsBody(invalidProtocol),
                         ReferenceBootstrapCodecStatus::InvalidProtocol,
                         "invalid request protocol accepted");

    std::array<std::uint8_t, 4> unchanged{};
    unchanged.fill(0xa5);
    auto before = unchanged;
    requireFailure(encodeRequestNetworkSettingsBody({2168}, unchanged),
                   ReferenceBootstrapCodecStatus::InvalidProtocol,
                   "invalid request encode accepted");
    require(unchanged == before, "failed request encode changed output");
    requireFailure(encodeRequestNetworkSettingsBody(
                       {1001}, std::span<std::uint8_t>{unchanged}.first(3)),
                   ReferenceBootstrapCodecStatus::OutputTooSmall,
                   "small request encode output accepted");
    require(unchanged == before, "small request encode changed output");
    requireFailure(convertRequestNetworkSettings1001To975Body(p975, unchanged),
                   ReferenceBootstrapCodecStatus::InvalidProtocol,
                   "wrong source request converted");
    require(unchanged == before, "failed request conversion changed output");
    requireFailure(convertRequestNetworkSettings1001To975Body(
                       p1001, std::span<std::uint8_t>{unchanged}.first(3)),
                   ReferenceBootstrapCodecStatus::OutputTooSmall,
                   "small request output accepted");
    require(unchanged == before, "small request output changed");
    for (std::size_t length : {std::size_t{0}, std::size_t{3}, std::size_t{5}}) {
        std::array<std::uint8_t, 5> bytes{{0, 0, 3, 0xe9, 0xaa}};
        requireFailure(convertRequestNetworkSettings1001To975Body(
                           std::span<std::uint8_t const>{bytes}.first(length), unchanged),
                       ReferenceBootstrapCodecStatus::InvalidLength,
                       "bad request conversion length accepted");
        require(unchanged == before, "bad request conversion length changed output");
    }
}

void testNetworkSettingsCodecAndConversion() {
    constexpr std::array<std::uint8_t, 10> kat{{
        0x34, 0x12, 0x01, 0x00, 0x01, 0x05, 0x00, 0x00, 0x80, 0x3f,
    }};
    auto decoded = decodeNetworkSettingsBody(kat);
    require(decoded.valid(), "network KAT decode failed");
    require(decoded.report.consumed == kat.size() && decoded.report.written == 0,
            "network decode accounting mismatch");
    require(decoded.value->threshold == 0x1234 && decoded.value->algorithm == 1 &&
                decoded.value->throttle && decoded.value->throttleThreshold == 5 &&
                std::bit_cast<std::uint32_t>(decoded.value->scalar) == 0x3f800000,
            "network KAT value mismatch");
    std::array<std::uint8_t, 10> encoded{};
    auto encodedResult = encodeNetworkSettingsBody(decoded.value.value(), encoded);
    require(encodedResult.valid() && encoded == kat,
            "network KAT re-encode mismatch");
    require(encodedResult.report.consumed == 0 &&
                encodedResult.report.written == encoded.size(),
            "network encode accounting mismatch");
    std::array<std::uint8_t, 10> converted{};
    auto convertedResult = convertNetworkSettings975To1001Body(kat, converted);
    require(convertedResult.valid() && converted == kat,
            "network exact conversion mismatch");
    require(convertedResult.report.consumed == kat.size() &&
                convertedResult.report.written == converted.size(),
            "network conversion accounting mismatch");
    auto inPlaceNetwork = kat;
    auto inPlaceNetworkResult = convertNetworkSettings975To1001Body(
        std::span<std::uint8_t const>{inPlaceNetwork}, inPlaceNetwork);
    require(inPlaceNetworkResult.valid() && inPlaceNetwork == kat,
            "in-place network conversion mismatch");

    for (auto algorithm : {std::uint16_t{0}, std::uint16_t{1}, UINT16_MAX}) {
        for (bool throttle : {false, true}) {
            NetworkSettingsBody body{UINT16_MAX, algorithm, throttle, UINT8_MAX,
                                     std::bit_cast<float>(std::uint32_t{0x3f800001})};
            encoded.fill(0);
            require(encodeNetworkSettingsBody(body, encoded).valid(),
                    "valid network boundary encode failed");
            auto roundTrip = decodeNetworkSettingsBody(encoded);
            require(roundTrip.valid() && roundTrip.value->threshold == UINT16_MAX &&
                        roundTrip.value->algorithm == algorithm &&
                        roundTrip.value->throttle == throttle &&
                        roundTrip.value->throttleThreshold == UINT8_MAX &&
                        std::bit_cast<std::uint32_t>(roundTrip.value->scalar) ==
                            0x3f800001,
                    "network boundary round-trip mismatch");
        }
    }

    for (std::size_t length : {std::size_t{0}, std::size_t{9}, std::size_t{11}}) {
        std::array<std::uint8_t, 11> bytes{};
        requireDecodeFailure(decodeNetworkSettingsBody(
                                 std::span<std::uint8_t const>{bytes}.first(length)),
                             ReferenceBootstrapCodecStatus::InvalidLength,
                             "bad network length accepted");
    }
    auto invalid = kat;
    invalid[2] = 2;
    invalid[3] = 0;
    requireDecodeFailure(decodeNetworkSettingsBody(invalid),
                         ReferenceBootstrapCodecStatus::InvalidCompressionAlgorithm,
                         "invalid algorithm accepted");
    invalid = kat;
    invalid[4] = 2;
    requireDecodeFailure(decodeNetworkSettingsBody(invalid),
                         ReferenceBootstrapCodecStatus::InvalidBoolean,
                         "invalid bool accepted");
    for (auto bits : {std::uint32_t{0x7fc00000}, std::uint32_t{0x7f800000},
                      std::uint32_t{0xff800000}}) {
        invalid = kat;
        invalid[6] = static_cast<std::uint8_t>(bits);
        invalid[7] = static_cast<std::uint8_t>(bits >> 8);
        invalid[8] = static_cast<std::uint8_t>(bits >> 16);
        invalid[9] = static_cast<std::uint8_t>(bits >> 24);
        requireDecodeFailure(decodeNetworkSettingsBody(invalid),
                             ReferenceBootstrapCodecStatus::InvalidFloat,
                             "non-finite float accepted");
    }

    std::array<std::uint8_t, 10> unchanged{};
    unchanged.fill(0xa5);
    auto before = unchanged;
    requireFailure(encodeNetworkSettingsBody({0, 2, false, 0, 1.0F}, unchanged),
                   ReferenceBootstrapCodecStatus::InvalidCompressionAlgorithm,
                   "invalid algorithm encoded");
    require(unchanged == before, "failed network encode changed output");
    requireFailure(encodeNetworkSettingsBody(
                       {0, 0, false, 0, std::numeric_limits<float>::infinity()}, unchanged),
                   ReferenceBootstrapCodecStatus::InvalidFloat,
                   "infinite float encoded");
    require(unchanged == before, "failed float encode changed output");
    requireFailure(encodeNetworkSettingsBody(
                       {0, 0, false, 0, 1.0F},
                       std::span<std::uint8_t>{unchanged}.first(9)),
                   ReferenceBootstrapCodecStatus::OutputTooSmall,
                   "small network encode output accepted");
    require(unchanged == before, "small network encode changed output");
    requireFailure(convertNetworkSettings975To1001Body(
                       kat, std::span<std::uint8_t>{unchanged}.first(9)),
                   ReferenceBootstrapCodecStatus::OutputTooSmall,
                   "small network output accepted");
    require(unchanged == before, "small network output changed");
    requireFailure(convertNetworkSettings975To1001Body(invalid, unchanged),
                   ReferenceBootstrapCodecStatus::InvalidFloat,
                   "invalid network body converted");
    require(unchanged == before, "failed network conversion changed output");

    auto requireAtomicConversionFailure = [&](std::span<std::uint8_t const> input,
                                              ReferenceBootstrapCodecStatus status,
                                              std::string_view message) {
        requireFailure(convertNetworkSettings975To1001Body(input, unchanged), status, message);
        require(unchanged == before, message);
    };
    std::array<std::uint8_t, 11> sized{};
    requireAtomicConversionFailure(std::span<std::uint8_t const>{sized}.first(9),
                                   ReferenceBootstrapCodecStatus::InvalidLength,
                                   "short network conversion changed output");
    requireAtomicConversionFailure(sized, ReferenceBootstrapCodecStatus::InvalidLength,
                                   "trailing network conversion changed output");
    invalid = kat;
    invalid[2] = 2;
    requireAtomicConversionFailure(invalid,
                                   ReferenceBootstrapCodecStatus::InvalidCompressionAlgorithm,
                                   "algorithm conversion changed output");
    invalid = kat;
    invalid[4] = 2;
    requireAtomicConversionFailure(invalid, ReferenceBootstrapCodecStatus::InvalidBoolean,
                                   "bool conversion changed output");
    for (auto bits : {std::uint32_t{0x7fc00000}, std::uint32_t{0x7f800000},
                      std::uint32_t{0xff800000}}) {
        invalid = kat;
        invalid[6] = static_cast<std::uint8_t>(bits);
        invalid[7] = static_cast<std::uint8_t>(bits >> 8);
        invalid[8] = static_cast<std::uint8_t>(bits >> 16);
        invalid[9] = static_cast<std::uint8_t>(bits >> 24);
        requireAtomicConversionFailure(invalid, ReferenceBootstrapCodecStatus::InvalidFloat,
                                       "non-finite conversion changed output");
    }
}

void testPlayStatusCodecAndConversion() {
    for (std::int32_t status = 0; status <= 9; ++status) {
        std::array<std::uint8_t, 4> expected{{0, 0, 0, static_cast<std::uint8_t>(status)}};
        auto decoded = decodePlayStatusBody(expected);
        require(decoded.valid() && decoded.value == PlayStatusBody{status},
                "play status decode mismatch");
        require(decoded.report.consumed == expected.size() && decoded.report.written == 0,
                "play status decode accounting mismatch");
        std::array<std::uint8_t, 4> encoded{};
        auto encodedResult = encodePlayStatusBody({status}, encoded);
        require(encodedResult.valid() && encoded == expected,
                "play status encode mismatch");
        require(encodedResult.report.consumed == 0 &&
                    encodedResult.report.written == encoded.size(),
                "play status encode accounting mismatch");
        encoded.fill(0);
        auto convertedResult = convertPlayStatus975To1001Body(expected, encoded);
        require(convertedResult.valid() && encoded == expected,
                "play status conversion mismatch");
        require(convertedResult.report.consumed == expected.size() &&
                    convertedResult.report.written == encoded.size(),
                "play status conversion accounting mismatch");
    }
    std::array<std::uint8_t, 4> inPlacePlay{{0, 0, 0, 1}};
    auto inPlacePlayResult = convertPlayStatus975To1001Body(
        std::span<std::uint8_t const>{inPlacePlay}, inPlacePlay);
    require(inPlacePlayResult.valid() && inPlacePlay == std::array<std::uint8_t, 4>{{0, 0, 0, 1}},
            "in-place play status conversion mismatch");
    for (std::size_t length : {std::size_t{0}, std::size_t{3}, std::size_t{5}}) {
        std::array<std::uint8_t, 5> bytes{};
        requireDecodeFailure(decodePlayStatusBody(
                                 std::span<std::uint8_t const>{bytes}.first(length)),
                             ReferenceBootstrapCodecStatus::InvalidLength,
                             "bad play status length accepted");
    }
    constexpr std::array<std::uint8_t, 4> invalidStatus{{0, 0, 0, 10}};
    requireDecodeFailure(decodePlayStatusBody(invalidStatus),
                         ReferenceBootstrapCodecStatus::InvalidPlayStatus,
                         "invalid play status accepted");
    std::array<std::uint8_t, 4> unchanged{};
    unchanged.fill(0xa5);
    auto before = unchanged;
    requireFailure(encodePlayStatusBody({-1}, unchanged),
                   ReferenceBootstrapCodecStatus::InvalidPlayStatus,
                   "negative play status encoded");
    require(unchanged == before, "failed play encode changed output");
    requireFailure(encodePlayStatusBody(
                       {1}, std::span<std::uint8_t>{unchanged}.first(3)),
                   ReferenceBootstrapCodecStatus::OutputTooSmall,
                   "small play encode output accepted");
    require(unchanged == before, "small play encode changed output");
    requireFailure(convertPlayStatus975To1001Body(invalidStatus, unchanged),
                   ReferenceBootstrapCodecStatus::InvalidPlayStatus,
                   "invalid play status converted");
    require(unchanged == before, "failed play conversion changed output");
    requireFailure(convertPlayStatus975To1001Body(
                       std::array<std::uint8_t, 4>{{0, 0, 0, 1}},
                       std::span<std::uint8_t>{unchanged}.first(3)),
                   ReferenceBootstrapCodecStatus::OutputTooSmall,
                   "small play output accepted");
    require(unchanged == before, "small play output changed");
    for (std::size_t length : {std::size_t{0}, std::size_t{3}, std::size_t{5}}) {
        std::array<std::uint8_t, 5> bytes{{0, 0, 0, 1, 0xaa}};
        requireFailure(convertPlayStatus975To1001Body(
                           std::span<std::uint8_t const>{bytes}.first(length), unchanged),
                       ReferenceBootstrapCodecStatus::InvalidLength,
                       "bad play conversion length accepted");
        require(unchanged == before, "bad play conversion length changed output");
    }
}

void testResourcePackChunkRequestCodecAndConversion() {
    constexpr std::string_view packId = "synthetic-pack";
    constexpr std::array<std::uint8_t, 19> kat{{
        0x0e, 's', 'y', 'n', 't', 'h', 'e', 't', 'i', 'c', '-', 'p', 'a', 'c', 'k',
        0x01, 0x00, 0x00, 0x00,
    }};

    auto decoded1001 = decodeResourcePackChunkRequest1001Body(kat);
    require(decoded1001.valid() && decoded1001.value->packId == packId &&
                decoded1001.value->chunkIndex == 1,
            "resource request p1001 KAT decode mismatch");
    require(decoded1001.report.consumed == kat.size() && decoded1001.report.written == 0,
            "resource request decode accounting mismatch");
    require(decoded1001.value->packId.data() ==
                reinterpret_cast<char const*>(kat.data() + 1),
            "resource request pack id was not borrowed");

    std::array<std::uint8_t, kat.size()> encoded{};
    auto encoded1001 = encodeResourcePackChunkRequest1001Body({packId, 1}, encoded);
    require(encoded1001.valid() && encoded == kat,
            "resource request p1001 KAT encode mismatch");
    require(encoded1001.report.consumed == 0 && encoded1001.report.written == kat.size(),
            "resource request encode accounting mismatch");

    auto decoded975 = decodeResourcePackChunkRequest975Body(kat);
    require(decoded975.valid() && decoded975.value->packId == packId &&
                decoded975.value->chunkIndex == 1,
            "resource request p975 KAT decode mismatch");
    require(decoded975.report.consumed == kat.size() && decoded975.report.written == 0,
            "resource request p975 decode accounting mismatch");
    encoded.fill(0);
    auto encoded975 = encodeResourcePackChunkRequest975Body({packId, 1}, encoded);
    require(encoded975.valid() && encoded == kat,
            "resource request p975 KAT encode mismatch");
    require(encoded975.report.consumed == 0 && encoded975.report.written == kat.size(),
            "resource request p975 encode accounting mismatch");

    std::array<std::uint8_t, kat.size()> converted{};
    auto conversion = convertResourcePackChunkRequest1001To975Body(kat, converted);
    require(conversion.valid() && converted == kat,
            "resource request conversion KAT mismatch");
    require(conversion.report.consumed == kat.size() &&
                conversion.report.written == kat.size(),
            "resource request conversion accounting mismatch");
    auto inPlace = kat;
    auto inPlaceResult = convertResourcePackChunkRequest1001To975Body(
        std::span<std::uint8_t const>{inPlace}, inPlace);
    require(inPlaceResult.valid() && inPlace == kat,
            "resource request exact in-place conversion mismatch");
    std::array<std::uint8_t, kat.size() + 1> overlapRight{};
    std::copy(kat.begin(), kat.end(), overlapRight.begin());
    auto overlapRightResult = convertResourcePackChunkRequest1001To975Body(
        std::span<std::uint8_t const>{overlapRight}.first(kat.size()),
        std::span<std::uint8_t>{overlapRight}.subspan(1));
    require(overlapRightResult.valid() &&
                std::equal(kat.begin(), kat.end(), overlapRight.begin() + 1),
            "resource request right-overlap conversion mismatch");
    std::array<std::uint8_t, kat.size() + 1> overlapLeft{};
    std::copy(kat.begin(), kat.end(), overlapLeft.begin() + 1);
    auto overlapLeftResult = convertResourcePackChunkRequest1001To975Body(
        std::span<std::uint8_t const>{overlapLeft}.subspan(1),
        std::span<std::uint8_t>{overlapLeft}.first(kat.size()));
    require(overlapLeftResult.valid() &&
                std::equal(kat.begin(), kat.end(), overlapLeft.begin()),
            "resource request left-overlap conversion mismatch");

    std::array<std::uint8_t, 140> buffer{};
    for (std::size_t length : {std::size_t{0}, std::size_t{1}, std::size_t{127},
                               std::size_t{128}}) {
        std::string id(length, 'x');
        auto result = encodeResourcePackChunkRequest1001Body({id, INT32_MAX}, buffer);
        auto const prefixLength = length < 128 ? 1U : 2U;
        auto const expectedLength = prefixLength + length + 4;
        require(result.valid() && result.report.written == expectedLength,
                "resource request string boundary encode failed");
        if (length == 127) {
            require(buffer[0] == 0x7f, "127-byte string prefix mismatch");
        } else if (length == 128) {
            require(buffer[0] == 0x80 && buffer[1] == 0x01,
                    "128-byte string prefix mismatch");
        }
        auto roundTrip = decodeResourcePackChunkRequest1001Body(
            std::span<std::uint8_t const>{buffer}.first(expectedLength));
        require(roundTrip.valid() && roundTrip.value->packId == id &&
                    roundTrip.value->chunkIndex == INT32_MAX &&
                    roundTrip.value->packId.data() ==
                        reinterpret_cast<char const*>(buffer.data() + prefixLength),
                "resource request string boundary round-trip mismatch");
    }

    for (auto index : {std::int32_t{0}, std::int32_t{1}, INT32_MAX}) {
        auto result = encodeResourcePackChunkRequest1001Body({packId, index}, buffer);
        auto roundTrip = decodeResourcePackChunkRequest1001Body(
            std::span<std::uint8_t const>{buffer}.first(result.report.written));
        require(result.valid() && roundTrip.valid() && roundTrip.value->chunkIndex == index,
                "resource request p1001 index boundary mismatch");
    }
    auto max975 = encodeResourcePackChunkRequest975Body({packId, UINT32_MAX}, buffer);
    auto max975RoundTrip = decodeResourcePackChunkRequest975Body(
        std::span<std::uint8_t const>{buffer}.first(max975.report.written));
    require(max975.valid() && max975RoundTrip.valid() &&
                max975RoundTrip.value->chunkIndex == UINT32_MAX,
            "resource request p975 UINT32_MAX mismatch");
    if constexpr (std::numeric_limits<std::size_t>::max() > UINT32_MAX) {
        auto const oversized = static_cast<std::size_t>(UINT32_MAX) + 1;
        require(!reference_bootstrap_codec_detail::resourcePackBodyLength(oversized).has_value(),
                "oversized resource pack id length accepted");
    }

    constexpr std::array<char, 3> opaqueId{{'a', '\0', static_cast<char>(0xff)}};
    auto opaqueEncoded = encodeResourcePackChunkRequest975Body(
        {{opaqueId.data(), opaqueId.size()}, 0}, buffer);
    auto opaqueDecoded = decodeResourcePackChunkRequest975Body(
        std::span<std::uint8_t const>{buffer}.first(opaqueEncoded.report.written));
    require(opaqueEncoded.valid() && opaqueDecoded.valid() &&
                opaqueDecoded.value->packId == std::string_view{opaqueId.data(), opaqueId.size()},
            "opaque pack id bytes were rejected or changed");

    constexpr std::array<std::uint8_t, 6> nonCanonical{{0x80, 0x00, 0, 0, 0, 0}};
    constexpr std::array<std::uint8_t, 5> unterminated{{0x80, 0x80, 0x80, 0x80, 0x80}};
    constexpr std::array<std::uint8_t, 5> overflow{{0xff, 0xff, 0xff, 0xff, 0x10}};
    for (auto input : {std::span<std::uint8_t const>{nonCanonical},
                       std::span<std::uint8_t const>{unterminated},
                       std::span<std::uint8_t const>{overflow}}) {
        requireDecodeFailure(decodeResourcePackChunkRequest975Body(input),
                             ReferenceBootstrapCodecStatus::InvalidVarUInt,
                             "invalid varuint accepted by p975");
        requireDecodeFailure(decodeResourcePackChunkRequest1001Body(input),
                             ReferenceBootstrapCodecStatus::InvalidVarUInt,
                             "invalid varuint accepted by p1001");
    }
    constexpr std::array<std::uint8_t, 7> declaredMismatch{{3, 'a', 'b', 0, 0, 0, 0}};
    constexpr std::array<std::uint8_t, 5> missingIndex{{1, 'x', 0, 0, 0}};
    constexpr std::array<std::uint8_t, 6> trailing{{0, 0, 0, 0, 0, 0xaa}};
    for (auto input : {std::span<std::uint8_t const>{declaredMismatch},
                       std::span<std::uint8_t const>{missingIndex},
                       std::span<std::uint8_t const>{trailing}}) {
        requireDecodeFailure(decodeResourcePackChunkRequest975Body(input),
                             ReferenceBootstrapCodecStatus::InvalidLength,
                             "invalid resource request length accepted");
        requireDecodeFailure(decodeResourcePackChunkRequest1001Body(input),
                             ReferenceBootstrapCodecStatus::InvalidLength,
                             "invalid p1001 resource request length accepted");
    }

    constexpr std::array<std::uint8_t, 5> negativeIndex{{0, 0xff, 0xff, 0xff, 0xff}};
    requireDecodeFailure(decodeResourcePackChunkRequest1001Body(negativeIndex),
                         ReferenceBootstrapCodecStatus::InvalidChunkIndex,
                         "negative p1001 chunk index decoded");
    std::array<std::uint8_t, kat.size()> unchanged{};
    unchanged.fill(0xa5);
    auto const before = unchanged;
    requireFailure(encodeResourcePackChunkRequest1001Body({packId, -1}, unchanged),
                   ReferenceBootstrapCodecStatus::InvalidChunkIndex,
                   "negative p1001 chunk index encoded");
    require(unchanged == before, "negative p1001 encode changed output");
    requireFailure(convertResourcePackChunkRequest1001To975Body(negativeIndex, unchanged),
                   ReferenceBootstrapCodecStatus::InvalidChunkIndex,
                   "negative p1001 chunk index converted");
    require(unchanged == before, "negative p1001 conversion changed output");
    for (auto input : {std::span<std::uint8_t const>{nonCanonical},
                       std::span<std::uint8_t const>{unterminated},
                       std::span<std::uint8_t const>{overflow}}) {
        requireFailure(convertResourcePackChunkRequest1001To975Body(input, unchanged),
                       ReferenceBootstrapCodecStatus::InvalidVarUInt,
                       "invalid varuint resource request converted");
        require(unchanged == before, "invalid varuint conversion changed output");
    }
    for (auto input : {std::span<std::uint8_t const>{declaredMismatch},
                       std::span<std::uint8_t const>{missingIndex},
                       std::span<std::uint8_t const>{trailing}}) {
        requireFailure(convertResourcePackChunkRequest1001To975Body(input, unchanged),
                       ReferenceBootstrapCodecStatus::InvalidLength,
                       "invalid-length resource request converted");
        require(unchanged == before, "invalid-length conversion changed output");
    }

    requireFailure(encodeResourcePackChunkRequest1001Body(
                       {packId, 1}, std::span<std::uint8_t>{unchanged}.first(kat.size() - 1)),
                   ReferenceBootstrapCodecStatus::OutputTooSmall,
                   "undersized p1001 resource output accepted");
    require(unchanged == before, "undersized p1001 encode changed output");
    requireFailure(encodeResourcePackChunkRequest975Body(
                       {packId, UINT32_MAX},
                       std::span<std::uint8_t>{unchanged}.first(kat.size() - 1)),
                   ReferenceBootstrapCodecStatus::OutputTooSmall,
                   "undersized p975 resource output accepted");
    require(unchanged == before, "undersized p975 encode changed output");
    requireFailure(convertResourcePackChunkRequest1001To975Body(
                       kat, std::span<std::uint8_t>{unchanged}.first(kat.size() - 1)),
                   ReferenceBootstrapCodecStatus::OutputTooSmall,
                   "undersized resource conversion output accepted");
    require(unchanged == before, "undersized resource conversion changed output");
}

void testRuntimeAndEvidenceBoundaries() {
    static_assert(!std::is_same_v<ReferenceBootstrapCodecTrust, EvidenceState>);
    static_assert(!std::is_same_v<ReferenceBootstrapCodecReport, ConversionReport>);
    ProtocolRegistry registry;
    require(!registry.isEnabled(1001), "reference codec enabled p1001");
    require(!registry.isKnown(2168), "reference codec registered p2168");
    require(kAdapterContracts.empty(), "reference codec populated adapter table");
    require(kP1001Target.identityEvidence == EvidenceState::ReferenceOnly,
            "reference codec promoted target evidence");
    for (auto const& requirement : kP1001BootstrapRequirements) {
        require(requirement.packetIdEvidence == EvidenceState::ReferenceOnly &&
                    requirement.schemaEvidence == EvidenceState::ReferenceOnly,
                "reference codec promoted requirement evidence");
    }
    require(kRequiredBootstrapGates[3] == BootstrapGateKind::GoldenRoundTrip,
            "golden gate changed");
    require(kTargetIdentityEvidenceTable.size() == 2 &&
                validTargetIdentityEvidenceTable(kTargetIdentityEvidenceTable),
            "identity evidence boundary changed");
}

} // namespace

void runReferenceBootstrapCodecTests() {
    testSourceAndContracts();
    testDescriptorsAndFingerprints();
    testRequestCodecAndConversion();
    testNetworkSettingsCodecAndConversion();
    testPlayStatusCodecAndConversion();
    testResourcePackChunkRequestCodecAndConversion();
    testRuntimeAndEvidenceBoundaries();
}

} // namespace magicstar::tests
