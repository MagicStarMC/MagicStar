#include "MagicStar/PacketAdapters/Common/SchemaFingerprint.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace magicstar::tests {

using namespace packet_adapters;

namespace {

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string{message});
    }
}

void requireStatus(P1001SchemaDescriptor const& descriptor, SchemaFingerprintStatus expected,
                   std::string_view message) {
    auto const result = fingerprintSchema(descriptor);
    require(result.report.status == expected, message);
    require(result.report.byteCount == 0, "failed fingerprint retained a byte count");
    require(result.evidence == EvidenceState::Missing, "failed fingerprint claimed evidence");
    require(result.digest().empty(), "failed fingerprint retained a digest");
}

std::array<SchemaFieldDescriptor, 2> sampleFields() {
    return {{
        {1, SchemaWireType::UInt8, FieldCardinality::Required, {}, {}, "mode"},
        {2, SchemaWireType::NestedSchema, FieldCardinality::Optional, "has-child", "child/v1", {}},
    }};
}

P1001SchemaDescriptor sampleDescriptor(std::span<SchemaFieldDescriptor const> fields) {
    return {
        kSchemaFingerprintFormatVersion,
        SchemaScope::TopLevelOnly,
        kP1001Target,
        kP1001BootstrapRequirements[0],
        kP1001Protocol,
        PacketDirection::ClientToServer,
        1,
        {"spec", "r1"},
        fields,
    };
}

void testCanonicalBytesAndKnownAnswer() {
    auto fields = sampleFields();
    auto descriptor = sampleDescriptor(fields);
    std::array<std::uint8_t, kMaxSchemaCanonicalBytes> actual{};
    auto const report = encodeCanonicalSchema(descriptor, actual);
    require(report.valid(), "sample canonical encoding failed");

    // Hand-written from the v1 byte contract, not produced through an encoder
    // helper.
    std::vector<std::uint8_t> const expected{
        0x4d, 0x53, 0x46, 0x50, 0x00, 0x01, 0x01, 0x01, 0x00, 0x07, 0x31, 0x2e, 0x32, 0x36, 0x2e,
        0x33, 0x30, 0x00, 0x00, 0x03, 0xe9, 0x00, 0x00, 0x03, 0xcf, 0x01, 0x00, 0x00, 0x03, 0xe9,
        0x01, 0x00, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00, 0x03, 0xe9, 0x00, 0x00, 0x03, 0xcf, 0x00,
        0x00, 0x00, 0x01, 0x01, 0x01, 0x00, 0x04, 0x73, 0x70, 0x65, 0x63, 0x00, 0x02, 0x72, 0x31,
        0x00, 0x02, 0x00, 0x01, 0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x6d, 0x6f, 0x64,
        0x65, 0x00, 0x02, 0x15, 0x02, 0x00, 0x09, 0x68, 0x61, 0x73, 0x2d, 0x63, 0x68, 0x69, 0x6c,
        0x64, 0x00, 0x08, 0x63, 0x68, 0x69, 0x6c, 0x64, 0x2f, 0x76, 0x31, 0x00, 0x00,
    };
    require(report.byteCount == expected.size(), "canonical byte count mismatch");
    require(std::equal(expected.begin(), expected.end(), actual.begin()),
            "canonical bytes differ from the hand-written v1 sequence");

    auto const fingerprint = fingerprintSchema(descriptor);
    require(fingerprint.valid(), "sample fingerprint failed");
    require(fingerprint.evidence == EvidenceState::ReferenceOnly, "fingerprint elevated evidence");
    require(fingerprint.digest() ==
                "85edf1e44b188189324927d5e73a3bcca78c44ad82f2a0d249a0f1ffc60db074",
            "schema fingerprint independent SHA-256 known answer");
}

void testDeterminismAndMutationSensitivity() {
    auto fields = sampleFields();
    auto descriptor = sampleDescriptor(fields);
    auto const baseline = fingerprintSchema(descriptor);
    require(baseline.valid(), "baseline fingerprint failed");

    auto otherFields = sampleFields();
    std::string sourceId = "spec";
    std::string revision = "r1";
    auto otherBacking = sampleDescriptor(otherFields);
    otherBacking.provenance = {sourceId, revision};
    require(fingerprintSchema(otherBacking).digest() == baseline.digest(),
            "backing addresses changed the digest");

    auto changed = descriptor;
    changed.clientWirePacketId = 8;
    changed.requirement = kP1001BootstrapRequirements[1];
    require(fingerprintSchema(changed).digest() != baseline.digest(),
            "identity change preserved digest");

    auto changedFields = fields;
    changedFields[0].cardinality = FieldCardinality::Repeated;
    changed.fields = changedFields;
    require(fingerprintSchema(changed).digest() != baseline.digest(), "field change preserved digest");

    changedFields = fields;
    changedFields[0].enumDomainTag = "other";
    changed = descriptor;
    changed.fields = changedFields;
    require(fingerprintSchema(changed).digest() != baseline.digest(), "tag change preserved digest");

    changed = descriptor;
    changed.provenance.sourceRevision = "r2";
    require(fingerprintSchema(changed).digest() != baseline.digest(),
            "provenance change preserved digest");
}

void testCanonicalRequirementCatalog() {
    static constexpr std::array<SchemaFieldDescriptor, 1> fields{{{
        1,
        SchemaWireType::Bool8,
        FieldCardinality::Required,
        {},
        {},
        {},
    }}};
    for (auto const& requirement : kP1001BootstrapRequirements) {
        P1001SchemaDescriptor descriptor{
            kSchemaFingerprintFormatVersion,
            SchemaScope::TopLevelOnly,
            kP1001Target,
            requirement,
            kP1001Protocol,
            requirement.key.direction,
            requirement.key.sourcePacketId,
            {"catalog", "p1001-r1"},
            fields,
        };
        auto const result = fingerprintSchema(descriptor);
        require(result.valid(), "canonical requirement fingerprint failed");
        require(result.evidence == EvidenceState::ReferenceOnly,
                "catalog fingerprint elevated evidence");
    }
}

void testIdentityFailures() {
    auto fields = sampleFields();
    auto descriptor = sampleDescriptor(fields);

    descriptor.formatVersion = 2;
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidFormatVersion,
                  "unknown format accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.scope = static_cast<SchemaScope>(9);
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidScope, "invalid scope accepted");

    descriptor = sampleDescriptor(fields);
    descriptor.target.release = static_cast<TargetRelease>(9);
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidTarget,
                  "invalid target enum accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.target = kMinecraft12640Target;
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidTarget, "unknown target accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.target.identityEvidence = EvidenceState::Verified;
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidTarget, "verified target accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.target.identityEvidence = static_cast<EvidenceState>(9);
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidTarget,
                  "invalid target evidence accepted");

    for (auto evidence : {EvidenceState::Missing, EvidenceState::Verified}) {
        descriptor = sampleDescriptor(fields);
        descriptor.requirement.packetIdEvidence = evidence;
        requireStatus(descriptor, SchemaFingerprintStatus::InvalidRequirementEvidence,
                      "packet-id evidence elevation accepted");
        descriptor = sampleDescriptor(fields);
        descriptor.requirement.schemaEvidence = evidence;
        requireStatus(descriptor, SchemaFingerprintStatus::InvalidRequirementEvidence,
                      "schema evidence elevation accepted");
    }
    descriptor = sampleDescriptor(fields);
    descriptor.requirement.schemaEvidence = static_cast<EvidenceState>(9);
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidRequirementEvidence,
                  "invalid requirement evidence accepted");

    descriptor = sampleDescriptor(fields);
    descriptor.requirement.key.sourcePacketId = 3;
    requireStatus(descriptor, SchemaFingerprintStatus::NonCanonicalRequirement,
                  "noncanonical requirement accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.protocol = 975;
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidProtocol,
                  "non-p1001 protocol accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.direction = PacketDirection::ServerToClient;
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidDirection,
                  "direction mismatch accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.direction = static_cast<PacketDirection>(9);
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidDirection,
                  "invalid direction accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.clientWirePacketId = 0;
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidWirePacketId,
                  "zero wire id accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.clientWirePacketId = 8;
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidWirePacketId,
                  "mismatched c2s wire id accepted");

    descriptor = sampleDescriptor(fields);
    descriptor.requirement = kP1001BootstrapRequirements[4];
    descriptor.direction = PacketDirection::ServerToClient;
    descriptor.clientWirePacketId = 200;
    require(fingerprintSchema(descriptor).valid(), "distinct s2c client wire id rejected");
}

void testProvenanceFailures() {
    auto fields = sampleFields();
    auto descriptor = sampleDescriptor(fields);
    descriptor.provenance.sourceId = {};
    requireStatus(descriptor, SchemaFingerprintStatus::MissingProvenance, "empty source accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.provenance.sourceRevision = {};
    requireStatus(descriptor, SchemaFingerprintStatus::MissingProvenance,
                  "empty revision accepted");

    std::string oversized(kMaxSchemaProvenanceBytes + 1, 'a');
    descriptor = sampleDescriptor(fields);
    descriptor.provenance.sourceId = oversized;
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidProvenance,
                  "oversized source accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.provenance.sourceRevision = "Upper";
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidProvenance,
                  "uppercase revision accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.provenance.sourceId = "\xc3\xa9";
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidProvenance,
                  "non-ascii source accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.provenance.sourceId = "private_key";
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidProvenance,
                  "forbidden provenance accepted");
}

void testFieldFailures() {
    static constexpr std::array<SchemaFieldDescriptor, 0> noFields{};
    auto descriptor = sampleDescriptor(noFields);
    requireStatus(descriptor, SchemaFingerprintStatus::MissingFields, "empty schema accepted");

    std::array<SchemaFieldDescriptor, kMaxSchemaFields + 1> tooMany{};
    for (std::size_t index = 0; index < tooMany.size(); ++index) {
        tooMany[index] = {
            static_cast<std::uint16_t>(index + 1),
            SchemaWireType::Bool8,
            FieldCardinality::Required,
            {},
            {},
            {},
        };
    }
    descriptor = sampleDescriptor(tooMany);
    requireStatus(descriptor, SchemaFingerprintStatus::TooManyFields, "too many fields accepted");

    auto fields = sampleFields();
    descriptor = sampleDescriptor(fields);
    fields[0].ordinal = 0;
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidFieldOrdinal,
                  "zero ordinal accepted");
    require(fingerprintSchema(descriptor).report.fieldIndex == 0, "zero ordinal field index lost");
    fields = sampleFields();
    descriptor = sampleDescriptor(fields);
    fields[1].ordinal = 1;
    requireStatus(descriptor, SchemaFingerprintStatus::DuplicateFieldOrdinal,
                  "duplicate ordinal accepted");
    fields = sampleFields();
    descriptor = sampleDescriptor(fields);
    fields[0].ordinal = 2;
    fields[1].ordinal = 1;
    requireStatus(descriptor, SchemaFingerprintStatus::NonCanonicalFieldOrder,
                  "descending fields accepted");

    fields = sampleFields();
    descriptor = sampleDescriptor(fields);
    fields[0].wireType = static_cast<SchemaWireType>(99);
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidWireType,
                  "invalid wire type accepted");
    fields = sampleFields();
    descriptor = sampleDescriptor(fields);
    fields[0].cardinality = static_cast<FieldCardinality>(99);
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidCardinality,
                  "invalid cardinality accepted");

    std::string oversizedTag(kMaxSchemaTagBytes + 1, 'a');
    fields = sampleFields();
    descriptor = sampleDescriptor(fields);
    fields[0].conditionTag = oversizedTag;
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidFieldTag, "oversized tag accepted");
    fields = sampleFields();
    descriptor = sampleDescriptor(fields);
    fields[0].conditionTag = "Bad";
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidFieldTag, "uppercase tag accepted");
    fields = sampleFields();
    descriptor = sampleDescriptor(fields);
    fields[0].enumDomainTag = "secret";
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidFieldTag, "forbidden tag accepted");

    fields = sampleFields();
    descriptor = sampleDescriptor(fields);
    fields[1].nestedSchemaTag = {};
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidNestedSchemaTag,
                  "nested schema without tag accepted");
    fields = sampleFields();
    descriptor = sampleDescriptor(fields);
    fields[0].nestedSchemaTag = "child/v1";
    requireStatus(descriptor, SchemaFingerprintStatus::InvalidNestedSchemaTag,
                  "scalar with nested tag accepted");
}

void testWireTypeCatalogAndBounds() {
    static constexpr std::array<SchemaWireType, 31> wireTypes{
        SchemaWireType::Bool8,
        SchemaWireType::UInt8,
        SchemaWireType::Int8,
        SchemaWireType::UInt16LittleEndian,
        SchemaWireType::UInt32LittleEndian,
        SchemaWireType::UInt64LittleEndian,
        SchemaWireType::Int32LittleEndian,
        SchemaWireType::Int64LittleEndian,
        SchemaWireType::Float32LittleEndian,
        SchemaWireType::Float64LittleEndian,
        SchemaWireType::VarUInt32,
        SchemaWireType::VarUInt64,
        SchemaWireType::VarInt32,
        SchemaWireType::VarInt64,
        SchemaWireType::ZigZag32,
        SchemaWireType::ZigZag64,
        SchemaWireType::VarUIntLengthBytes,
        SchemaWireType::VarUIntLengthUtf8,
        SchemaWireType::Uuid128,
        SchemaWireType::LittleEndianNbt,
        SchemaWireType::NestedSchema,
        SchemaWireType::UInt16BigEndian,
        SchemaWireType::UInt32BigEndian,
        SchemaWireType::UInt64BigEndian,
        SchemaWireType::Int16LittleEndian,
        SchemaWireType::Int16BigEndian,
        SchemaWireType::Int32BigEndian,
        SchemaWireType::Int64BigEndian,
        SchemaWireType::Float32BigEndian,
        SchemaWireType::Float64BigEndian,
        SchemaWireType::NetworkLittleEndianNbt,
    };
    for (auto wireType : wireTypes) {
        std::array<SchemaFieldDescriptor, 1> fields{{{
            1,
            wireType,
            FieldCardinality::Required,
            {},
            wireType == SchemaWireType::NestedSchema ? "nested/v1" : std::string_view{},
            {},
        }}};
        require(fingerprintSchema(sampleDescriptor(fields)).valid(),
                "stable wire type was rejected");
    }

    auto fields = sampleFields();
    auto descriptor = sampleDescriptor(fields);
    std::array<std::uint8_t, 1> output{};
    auto const report = encodeCanonicalSchema(descriptor, output);
    require(report.status == SchemaFingerprintStatus::OutputTooSmall, "small output was accepted");
    require(report.byteCount == 0, "small output reported partial bytes");
}

void testExactMaximumBounds() {
    std::string const maximumTag(kMaxSchemaTagBytes, 'a');
    std::string const maximumProvenance(kMaxSchemaProvenanceBytes, 'b');
    std::array<SchemaFieldDescriptor, kMaxSchemaFields> fields{};
    for (std::size_t index = 0; index < fields.size(); ++index) {
        fields[index] = {
            static_cast<std::uint16_t>(index + 1),
            SchemaWireType::NestedSchema,
            FieldCardinality::Repeated,
            maximumTag,
            maximumTag,
            maximumTag,
        };
    }

    auto descriptor = sampleDescriptor(fields);
    descriptor.provenance = {maximumProvenance, maximumProvenance};
    std::array<std::uint8_t, kMaxSchemaCanonicalBytes> canonical{};
    auto const report = encodeCanonicalSchema(descriptor, canonical);
    require(report.valid(), "exact maximum schema bounds were rejected");
    require(report.byteCount == kMaxSchemaCanonicalBytes,
            "maximum schema did not fill the computed canonical bound");
    require(fingerprintSchema(descriptor).valid(), "maximum schema fingerprint failed");
}

void testEvidenceAndRuntimeBoundaries() {
    static_assert(kP1001BootstrapRequirements.size() == 13);
    static_assert(kMaxSchemaCanonicalBytes == 52024);
    require(kAdapterContracts.empty(), "schema fingerprints populated adapter contracts");
    require(kAdapterRegistry.valid(), "schema fingerprints invalidated adapter registry");
    require(kP1001Target.identityEvidence == EvidenceState::ReferenceOnly,
            "p1001 target was elevated");
    for (auto const& requirement : kP1001BootstrapRequirements) {
        require(requirement.packetIdEvidence == EvidenceState::ReferenceOnly &&
                    requirement.schemaEvidence == EvidenceState::ReferenceOnly,
                "p1001 requirement evidence was elevated");
    }
}

} // namespace

void runSchemaFingerprintTests() {
    testCanonicalBytesAndKnownAnswer();
    testDeterminismAndMutationSensitivity();
    testCanonicalRequirementCatalog();
    testIdentityFailures();
    testProvenanceFailures();
    testFieldFailures();
    testWireTypeCatalogAndBounds();
    testExactMaximumBounds();
    testEvidenceAndRuntimeBoundaries();
}

} // namespace magicstar::tests
