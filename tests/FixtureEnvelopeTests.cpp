#include "MagicStar/PacketAdapters/Common/FixtureEnvelope.h"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace magicstar::tests {

using namespace packet_adapters;

namespace {

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string{message});
    }
}

void requireValidation(
    FixtureEnvelope const& fixture,
    FixtureValidation expected,
    std::string_view message
) {
    auto const actual = fixture.validate();
    if (actual != expected) {
        throw std::runtime_error(
            std::string{message} + ": expected " + std::to_string(static_cast<int>(expected))
            + ", got " + std::to_string(static_cast<int>(actual))
        );
    }
}

ProtocolPair pairFor(ProtocolId clientProtocol, PacketDirection direction) {
    if (direction == PacketDirection::ClientToServer) {
        return {clientProtocol, 975};
    }
    return {975, clientProtocol};
}

FixtureEnvelope synthetic(
    ProtocolId clientProtocol = 944,
    PacketDirection direction = PacketDirection::ClientToServer
) {
    FixtureEnvelope fixture;
    fixture.schemaVersion = kFixtureSchemaVersion;
    fixture.sourceKind = FixtureSourceKind::SyntheticProtocolOnly;
    fixture.sourceId = "unit-test";
    fixture.sourceBuild = "fixture-v1";
    fixture.clientProtocol = clientProtocol;
    fixture.canonicalProtocol = 975;
    fixture.direction = direction;
    fixture.protocols = pairFor(clientProtocol, direction);
    fixture.packetId = 1;
    fixture.packetName = "MovePlayer";
    fixture.compression = FixtureCompression::Uncompressed;
    fixture.redaction = FixtureRedaction::NotApplicable;
    return fixture;
}

FixtureEnvelope reference(
    ProtocolId clientProtocol = 944,
    PacketDirection direction = PacketDirection::ClientToServer
) {
    auto fixture = synthetic(clientProtocol, direction);
    fixture.sourceKind = FixtureSourceKind::ReferenceSchema;
    fixture.sourceId = "bedrock-protocol-docs";
    fixture.sourceBuild = "reference-commit";
    return fixture;
}

FixtureEnvelope captured(
    ProtocolId clientProtocol = 944,
    PacketDirection direction = PacketDirection::ClientToServer,
    std::vector<std::uint8_t> payload = {1, 2, 3}
) {
    auto fixture = synthetic(clientProtocol, direction);
    fixture.sourceKind = FixtureSourceKind::CapturedRedacted;
    fixture.sourceId = "disposable-online-bds";
    fixture.sourceBuild = "1.26.20.5";
    fixture.redaction = FixtureRedaction::PayloadRedacted;
    fixture.payload = std::move(payload);
    fixture.rawLength = static_cast<std::uint32_t>(fixture.payload.size());
    fixture.encodedLength = static_cast<std::uint32_t>(fixture.payload.size());
    fixture.payloadSha256 = sha256Hex(fixture.payload);
    return fixture;
}

FixtureEnvelope capturedMetadataOnly(
    ProtocolId clientProtocol = 944,
    PacketDirection direction = PacketDirection::ClientToServer
) {
    auto fixture = captured(clientProtocol, direction, {});
    fixture.redaction = FixtureRedaction::MetadataOnly;
    fixture.payloadSha256.clear();
    return fixture;
}

void testSha256KnownAnswers() {
    require(
        sha256Hex(std::span<std::uint8_t const>{})
            == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
        "SHA-256 empty-string known answer"
    );
    std::vector<std::uint8_t> abc{'a', 'b', 'c'};
    require(
        sha256Hex(abc) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
        "SHA-256 abc known answer"
    );
    std::string const twoBlockVector =
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    require(
        sha256Hex(std::span{
            reinterpret_cast<std::uint8_t const*>(twoBlockVector.data()),
            twoBlockVector.size(),
        }) == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1",
        "SHA-256 two-block known answer"
    );
}

void testLegalProtocolPairs() {
    static constexpr std::array<std::pair<ProtocolId, PacketDirection>, 4> cases{{
        {944, PacketDirection::ClientToServer},
        {1001, PacketDirection::ClientToServer},
        {944, PacketDirection::ServerToClient},
        {1001, PacketDirection::ServerToClient},
    }};

    for (auto const& [clientProtocol, direction] : cases) {
        auto fixture = synthetic(clientProtocol, direction);
        requireValidation(fixture, FixtureValidation::Valid, "legal adapter fixture");
        require(fixture.isAdapterEvidence(), "legal pair is adapter evidence");
        require(!fixture.hasWirePayloadEvidence(), "synthetic pair is not wire payload evidence");
    }

    auto schema = reference(1001, PacketDirection::ServerToClient);
    requireValidation(schema, FixtureValidation::Valid, "reference schema fixture");
    require(schema.isAdapterEvidence(), "reference schema is protocol adapter evidence");
    require(!schema.hasWirePayloadEvidence(), "reference schema is not wire payload evidence");
}

void testNativeObservations() {
    for (auto direction : {PacketDirection::ClientToServer, PacketDirection::ServerToClient}) {
        auto fixture = synthetic(975, direction);
        require(fixture.protocols == ProtocolPair{975, 975}, "native pair is canonical");
        requireValidation(fixture, FixtureValidation::Valid, "native p975 observation");
        require(!fixture.isAdapterEvidence(), "native p975 is not adapter evidence");
        require(!fixture.hasWirePayloadEvidence(), "synthetic native observation has no wire payload");
    }

    auto wire = captured(975, PacketDirection::ServerToClient);
    requireValidation(wire, FixtureValidation::Valid, "captured native observation");
    require(!wire.isAdapterEvidence(), "captured native p975 is not adapter evidence");
    require(wire.hasWirePayloadEvidence(), "captured native p975 is wire payload evidence");
}

void testPairAndProtocolFailures() {
    auto fixture = synthetic();
    fixture.protocols = {975, 944};
    requireValidation(fixture, FixtureValidation::InvalidPair, "reversed client-to-server pair");

    fixture = synthetic(944, PacketDirection::ServerToClient);
    fixture.protocols = {944, 975};
    requireValidation(fixture, FixtureValidation::InvalidPair, "reversed server-to-client pair");

    fixture = synthetic();
    fixture.protocols = {1001, 975};
    requireValidation(fixture, FixtureValidation::InvalidPair, "pair disagrees with client protocol");

    fixture = synthetic();
    fixture.clientProtocol = 766;
    fixture.protocols = {766, 975};
    requireValidation(fixture, FixtureValidation::InvalidProtocol, "disabled p766 protocol");

    fixture = synthetic();
    fixture.clientProtocol = 1234;
    fixture.protocols = {1234, 975};
    requireValidation(fixture, FixtureValidation::InvalidProtocol, "unknown protocol");

    fixture = synthetic();
    fixture.canonicalProtocol = 944;
    requireValidation(fixture, FixtureValidation::InvalidProtocol, "noncanonical BDS protocol");
}

void testEnumAndSchemaFailures() {
    auto fixture = synthetic();
    fixture.schemaVersion = 2;
    requireValidation(fixture, FixtureValidation::InvalidSchemaVersion, "unknown schema version");

    fixture = synthetic();
    fixture.sourceKind = static_cast<FixtureSourceKind>(9);
    requireValidation(fixture, FixtureValidation::InvalidSource, "invalid source enum");

    fixture = synthetic();
    fixture.redaction = static_cast<FixtureRedaction>(9);
    requireValidation(fixture, FixtureValidation::InvalidRedaction, "invalid redaction enum");

    fixture = synthetic();
    fixture.compression = static_cast<FixtureCompression>(9);
    requireValidation(fixture, FixtureValidation::InvalidCompression, "invalid compression enum");

    fixture = synthetic();
    fixture.direction = static_cast<PacketDirection>(9);
    requireValidation(fixture, FixtureValidation::InvalidDirection, "invalid direction enum");
}

void testProvenanceAndPacketIdentityFailures() {
    auto fixture = synthetic();
    fixture.sourceId.clear();
    requireValidation(fixture, FixtureValidation::MissingProvenance, "missing source id");

    fixture = synthetic();
    fixture.sourceBuild.clear();
    requireValidation(fixture, FixtureValidation::MissingProvenance, "missing source build");

    fixture = synthetic();
    fixture.sourceId.assign(kMaxFixtureMetadataBytes + 1, 'a');
    requireValidation(fixture, FixtureValidation::InvalidSource, "oversized source id");

    fixture = synthetic();
    fixture.sourceBuild = "build\ninjected";
    requireValidation(fixture, FixtureValidation::InvalidSource, "source build line break");

    fixture = synthetic();
    fixture.packetId = 0;
    requireValidation(fixture, FixtureValidation::InvalidPacketIdentity, "zero packet id");

    fixture = synthetic();
    fixture.packetName.clear();
    requireValidation(fixture, FixtureValidation::InvalidPacketIdentity, "empty packet name");

    fixture = synthetic();
    fixture.packetName.assign(kMaxFixtureMetadataBytes + 1, 'a');
    requireValidation(fixture, FixtureValidation::InvalidPacketIdentity, "oversized packet name");

    fixture = synthetic();
    fixture.packetName = "MovePlayer\rInjected";
    requireValidation(fixture, FixtureValidation::InvalidPacketIdentity, "packet name line break");
}

void testForbiddenMarkers() {
    auto fixture = synthetic();
    fixture.sourceId = "capture-JWT-redacted";
    requireValidation(fixture, FixtureValidation::ForbiddenMarker, "source id secret marker");

    fixture = synthetic();
    fixture.sourceBuild = "PRIVATE_KEY_removed";
    requireValidation(fixture, FixtureValidation::ForbiddenMarker, "source build secret marker");

    fixture = synthetic();
    fixture.packetName = "Access_TokenPacket";
    requireValidation(fixture, FixtureValidation::ForbiddenMarker, "packet name secret marker");

    fixture = captured();
    std::string payload = "prefix-AuThOrIzAtIoN: BeArEr-redacted";
    fixture.payload.assign(payload.begin(), payload.end());
    fixture.rawLength = fixture.encodedLength = static_cast<std::uint32_t>(fixture.payload.size());
    fixture.payloadSha256 = sha256Hex(fixture.payload);
    requireValidation(fixture, FixtureValidation::ForbiddenMarker, "payload bearer marker");

    fixture = captured();
    payload = "prefix-PRIVATE_KEY-suffix";
    fixture.payload.assign(payload.begin(), payload.end());
    fixture.rawLength = fixture.encodedLength = static_cast<std::uint32_t>(fixture.payload.size());
    fixture.payloadSha256 = sha256Hex(fixture.payload);
    requireValidation(fixture, FixtureValidation::ForbiddenMarker, "payload private-key marker");
}

void testSourceAndRedactionPolicy() {
    auto fixture = synthetic();
    fixture.redaction = FixtureRedaction::MetadataOnly;
    requireValidation(fixture, FixtureValidation::InvalidRedaction, "synthetic redaction is not applicable");

    fixture = reference();
    fixture.payload = {1};
    fixture.rawLength = fixture.encodedLength = 1;
    fixture.payloadSha256 = sha256Hex(fixture.payload);
    requireValidation(fixture, FixtureValidation::InvalidRedaction, "reference cannot retain payload");

    fixture = capturedMetadataOnly();
    requireValidation(fixture, FixtureValidation::Valid, "metadata-only capture");
    require(fixture.isAdapterEvidence(), "metadata-only capture retains protocol evidence");
    require(!fixture.hasWirePayloadEvidence(), "metadata-only capture has no wire payload evidence");

    for (auto compression : {FixtureCompression::Zlib, FixtureCompression::Snappy}) {
        fixture = capturedMetadataOnly();
        fixture.compression = compression;
        requireValidation(fixture, FixtureValidation::Valid, "metadata-only capture compression label");
        require(!fixture.hasWirePayloadEvidence(), "compression metadata is not retained payload");
    }

    fixture = capturedMetadataOnly();
    fixture.payload = {1};
    requireValidation(fixture, FixtureValidation::InvalidRedaction, "metadata-only capture payload");

    fixture = capturedMetadataOnly();
    fixture.rawLength = 1;
    requireValidation(fixture, FixtureValidation::InvalidRedaction, "metadata-only capture raw length");

    fixture = capturedMetadataOnly();
    fixture.encodedLength = 1;
    requireValidation(fixture, FixtureValidation::InvalidRedaction, "metadata-only capture encoded length");

    fixture = capturedMetadataOnly();
    fixture.payloadSha256 = sha256Hex(fixture.payload);
    requireValidation(fixture, FixtureValidation::InvalidRedaction, "metadata-only capture hash");

    fixture = capturedMetadataOnly();
    fixture.redaction = FixtureRedaction::NotApplicable;
    requireValidation(fixture, FixtureValidation::InvalidRedaction, "capture cannot omit redaction");
}

void testCapturedPayloadValidation() {
    auto fixture = captured();
    requireValidation(fixture, FixtureValidation::Valid, "redacted capture");
    require(fixture.isAdapterEvidence(), "captured nonnative pair is adapter evidence");
    require(fixture.hasWirePayloadEvidence(), "valid capture is wire payload evidence");

    fixture = captured(944, PacketDirection::ClientToServer, {});
    requireValidation(fixture, FixtureValidation::Valid, "captured empty packet body");
    require(fixture.hasWirePayloadEvidence(), "captured empty body has explicit wire evidence");

    fixture = captured();
    fixture.compression = FixtureCompression::Zlib;
    requireValidation(fixture, FixtureValidation::InvalidCompression, "zlib capture unsupported");

    fixture = captured();
    fixture.compression = FixtureCompression::Snappy;
    requireValidation(fixture, FixtureValidation::InvalidCompression, "snappy capture unsupported");

    fixture = captured();
    --fixture.rawLength;
    requireValidation(fixture, FixtureValidation::InvalidLength, "raw length mismatch");

    fixture = captured();
    --fixture.encodedLength;
    requireValidation(fixture, FixtureValidation::InvalidLength, "encoded length mismatch");

    fixture = captured();
    fixture.rawLength = static_cast<std::uint32_t>(kMaxFixturePayloadBytes + 1);
    requireValidation(fixture, FixtureValidation::PayloadTooLarge, "raw length over limit");

    fixture = captured();
    fixture.encodedLength = static_cast<std::uint32_t>(kMaxFixturePayloadBytes + 1);
    requireValidation(fixture, FixtureValidation::PayloadTooLarge, "encoded length over limit");

    fixture = captured();
    fixture.payload.assign(kMaxFixturePayloadBytes + 1, 1);
    fixture.rawLength = fixture.encodedLength = static_cast<std::uint32_t>(fixture.payload.size());
    requireValidation(fixture, FixtureValidation::PayloadTooLarge, "payload over limit");

    fixture = captured(
        944,
        PacketDirection::ClientToServer,
        std::vector<std::uint8_t>(kMaxFixturePayloadBytes, 1)
    );
    requireValidation(fixture, FixtureValidation::Valid, "payload at size limit");

    fixture = captured();
    fixture.payloadSha256[0] = fixture.payloadSha256[0] == '0' ? '1' : '0';
    requireValidation(fixture, FixtureValidation::InvalidHash, "hash value mismatch");

    fixture = captured();
    fixture.payloadSha256.pop_back();
    requireValidation(fixture, FixtureValidation::InvalidHash, "short hash");

    fixture = captured();
    fixture.payloadSha256[0] = 'A';
    requireValidation(fixture, FixtureValidation::InvalidHash, "uppercase hash");

    fixture = captured();
    fixture.payloadSha256[0] = 'g';
    requireValidation(fixture, FixtureValidation::InvalidHash, "nonhex hash");

    fixture = captured();
    fixture.payloadSha256.clear();
    require(!fixture.hasWirePayloadEvidence(), "invalid capture cannot claim wire evidence");
    require(!fixture.isAdapterEvidence(), "invalid fixture cannot claim adapter evidence");
}

} // namespace

void runFixtureEnvelopeTests() {
    testSha256KnownAnswers();
    testLegalProtocolPairs();
    testNativeObservations();
    testPairAndProtocolFailures();
    testEnumAndSchemaFailures();
    testProvenanceAndPacketIdentityFailures();
    testForbiddenMarkers();
    testSourceAndRedactionPolicy();
    testCapturedPayloadValidation();
}

} // namespace magicstar::tests
