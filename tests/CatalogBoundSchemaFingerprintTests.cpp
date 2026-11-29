#include "MagicStar/PacketAdapters/Common/CatalogBoundSchemaFingerprint.h"
#include "MagicStar/ProtocolRegistry.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace magicstar::tests {

namespace {

using namespace packet_adapters;

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string{message});
    }
}

std::array<SchemaFieldDescriptor, 2> sampleFields() {
    return {{{1, SchemaWireType::UInt8, FieldCardinality::Required, {}, {}, "mode"},
             {2, SchemaWireType::NestedSchema, FieldCardinality::Optional, "has-child",
              "child/v1", {}}}};
}

CatalogBoundSchemaDescriptor sampleDescriptor(std::span<SchemaFieldDescriptor const> fields,
                                              std::size_t row = 0) {
    auto const& entry = kP1001ReferencePacketCatalogEntries[row];
    return {
        kCatalogBoundSchemaFingerprintFormatVersion,
        {kSchemaFingerprintFormatVersion,
         SchemaScope::TopLevelOnly,
         kP1001Target,
         kP1001BootstrapRequirements[row],
         kP1001Protocol,
         entry.requirementKey.direction,
         entry.clientWirePacketId,
         {"spec", "r1"},
         fields},
    };
}

void requireStatus(CatalogBoundSchemaDescriptor const& descriptor,
                   CatalogBoundSchemaFingerprintStatus expected,
                   std::string_view message) {
    auto const result = fingerprintCatalogBoundSchema(descriptor);
    require(result.report.status == expected, message);
    require(result.report.byteCount == 0, "failed v2 fingerprint retained byte count");
    require(!result.trust.has_value(), "failed v2 fingerprint claimed trust");
    require(result.digest().empty(), "failed v2 fingerprint retained digest");
}

void testCanonicalBytesAndKnownAnswer() {
    auto fields = sampleFields();
    auto descriptor = sampleDescriptor(fields);
    std::array<std::uint8_t, kMaxCatalogBoundSchemaCanonicalBytes> actual{};
    auto const report = encodeCanonicalCatalogBoundSchema(descriptor, actual);
    require(report.valid(), "catalog-bound sample encoding failed");

    // Every byte below is written from the v2 contract, including the hand-written v1 KAT.
    std::vector<std::uint8_t> const expected{
        0x4d, 0x53, 0x43, 0x42, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x26,
        0x6d, 0x61, 0x67, 0x69, 0x63, 0x73, 0x74, 0x61, 0x72, 0x2f, 0x70, 0x31,
        0x30, 0x30, 0x31, 0x2d, 0x62, 0x6f, 0x6f, 0x74, 0x73, 0x74, 0x72, 0x61,
        0x70, 0x2d, 0x72, 0x65, 0x66, 0x65, 0x72, 0x65, 0x6e, 0x63, 0x65, 0x2f,
        0x76, 0x31, 0x01, 0x00, 0x28, 0x36, 0x33, 0x35, 0x33, 0x63, 0x34, 0x39,
        0x62, 0x61, 0x66, 0x33, 0x32, 0x65, 0x64, 0x62, 0x30, 0x36, 0x66, 0x62,
        0x36, 0x61, 0x66, 0x37, 0x61, 0x33, 0x63, 0x39, 0x63, 0x32, 0x39, 0x62,
        0x61, 0x66, 0x66, 0x39, 0x65, 0x32, 0x66, 0x36, 0x66, 0x00, 0x07, 0x49,
        0x44, 0x4c, 0x6f, 0x67, 0x69, 0x6e, 0x01, 0x00, 0x00, 0x03, 0xe9, 0x00,
        0x00, 0x03, 0xcf, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00,
        0x00, 0x00, 0x67,
        0x4d, 0x53, 0x46, 0x50, 0x00, 0x01, 0x01, 0x01, 0x00, 0x07, 0x31, 0x2e,
        0x32, 0x36, 0x2e, 0x33, 0x30, 0x00, 0x00, 0x03, 0xe9, 0x00, 0x00, 0x03,
        0xcf, 0x01, 0x00, 0x00, 0x03, 0xe9, 0x01, 0x00, 0x00, 0x00, 0x01, 0x01,
        0x00, 0x00, 0x03, 0xe9, 0x00, 0x00, 0x03, 0xcf, 0x00, 0x00, 0x00, 0x01,
        0x01, 0x01, 0x00, 0x04, 0x73, 0x70, 0x65, 0x63, 0x00, 0x02, 0x72, 0x31,
        0x00, 0x02, 0x00, 0x01, 0x02, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04,
        0x6d, 0x6f, 0x64, 0x65, 0x00, 0x02, 0x15, 0x02, 0x00, 0x09, 0x68, 0x61,
        0x73, 0x2d, 0x63, 0x68, 0x69, 0x6c, 0x64, 0x00, 0x08, 0x63, 0x68, 0x69,
        0x6c, 0x64, 0x2f, 0x76, 0x31, 0x00, 0x00,
    };
    require(report.byteCount == expected.size(), "v2 canonical byte count mismatch");
    for (std::size_t index = 0; index < expected.size(); ++index) {
        if (expected[index] != actual[index]) {
            throw std::runtime_error("v2 canonical differs from hand-written KAT at byte " +
                                     std::to_string(index) + ": expected " +
                                     std::to_string(expected[index]) + ", actual " +
                                     std::to_string(actual[index]));
        }
    }

    auto const fingerprint = fingerprintCatalogBoundSchema(descriptor);
    require(fingerprint.valid(), "catalog-bound sample fingerprint failed");
    require(fingerprint.trust == CatalogBoundSchemaTrust::ReferenceOnly,
            "catalog-bound trust mismatch");
    require(fingerprint.digest() ==
                "71ef200f43f6f51582353a0fe9d7816dc0eeaba4a25c51ed1df87e6ff2f3f7c7",
            "catalog-bound independent SHA-256 KAT");
}

void testDeterminismAndMutationSensitivity() {
    auto fields = sampleFields();
    auto descriptor = sampleDescriptor(fields);
    auto const baseline = fingerprintCatalogBoundSchema(descriptor);
    require(baseline.valid(), "v2 baseline failed");

    auto otherFields = sampleFields();
    std::string source{"spec"};
    std::string revision{"r1"};
    auto other = sampleDescriptor(otherFields);
    other.schema.provenance = {source, revision};
    require(fingerprintCatalogBoundSchema(other).digest() == baseline.digest(),
            "backing addresses changed v2 digest");

    auto changedFields = fields;
    changedFields[0].cardinality = FieldCardinality::Repeated;
    auto changed = descriptor;
    changed.schema.fields = changedFields;
    require(fingerprintCatalogBoundSchema(changed).digest() != baseline.digest(),
            "field mutation preserved v2 digest");

    changed = descriptor;
    changed.schema.provenance.sourceRevision = "r2";
    require(fingerprintCatalogBoundSchema(changed).digest() != baseline.digest(),
            "provenance mutation preserved v2 digest");

    for (std::size_t row = 0; row < kP1001ReferencePacketCatalogEntries.size(); ++row) {
        auto rowDescriptor = sampleDescriptor(fields, row);
        auto result = fingerprintCatalogBoundSchema(rowDescriptor);
        require(result.valid(), "catalog row binding failed");
        if (row != 0) {
            require(result.digest() != baseline.digest(), "catalog row mutation preserved digest");
        }
    }
}

void testValidationOrderAndCatalogBinding() {
    auto fields = sampleFields();
    auto descriptor = sampleDescriptor(fields);
    descriptor.formatVersion = 3;
    descriptor.schema.formatVersion = 9;
    requireStatus(descriptor, CatalogBoundSchemaFingerprintStatus::InvalidFormatVersion,
                  "outer version was not checked first");

    descriptor = sampleDescriptor(fields);
    descriptor.schema.formatVersion = 2;
    auto result = fingerprintCatalogBoundSchema(descriptor);
    require(result.report.status == CatalogBoundSchemaFingerprintStatus::InvalidSchemaV1,
            "inner version error was not wrapped");
    require(result.report.schemaReport.status == SchemaFingerprintStatus::InvalidFormatVersion,
            "inner version status was not retained");

    descriptor = sampleDescriptor(fields);
    auto badFields = fields;
    badFields[1].ordinal = 1;
    descriptor.schema.fields = badFields;
    result = fingerprintCatalogBoundSchema(descriptor);
    require(result.report.status == CatalogBoundSchemaFingerprintStatus::InvalidSchemaV1,
            "representative v1 error was not wrapped");
    require(result.report.schemaReport.status == SchemaFingerprintStatus::DuplicateFieldOrdinal &&
                result.report.schemaReport.fieldIndex == 1,
            "v1 field error detail was not retained");

    descriptor = sampleDescriptor(fields);
    descriptor.schema.requirement.key.sourcePacketId = 999;
    requireStatus(descriptor, CatalogBoundSchemaFingerprintStatus::InvalidSchemaV1,
                  "unknown requirement reached catalog lookup");
    descriptor = sampleDescriptor(fields);
    descriptor.schema.requirement.key.protocols = {975, 1001};
    requireStatus(descriptor, CatalogBoundSchemaFingerprintStatus::InvalidSchemaV1,
                  "reversed requirement reached catalog lookup");
    descriptor = sampleDescriptor(fields);
    descriptor.schema.requirement.key.protocols = {975, 975};
    requireStatus(descriptor, CatalogBoundSchemaFingerprintStatus::InvalidSchemaV1,
                  "p975 requirement reached catalog lookup");
    descriptor = sampleDescriptor(fields);
    descriptor.schema.requirement.key.protocols = {2168, 975};
    requireStatus(descriptor, CatalogBoundSchemaFingerprintStatus::InvalidSchemaV1,
                  "p2168 requirement reached catalog lookup");

    descriptor = sampleDescriptor(fields);
    descriptor.schema.clientWirePacketId = 2;
    requireStatus(descriptor, CatalogBoundSchemaFingerprintStatus::InvalidSchemaV1,
                  "wrong C2S wire identity escaped v1");

    descriptor = sampleDescriptor(fields, 4);
    descriptor.schema.clientWirePacketId = 999;
    requireStatus(descriptor, CatalogBoundSchemaFingerprintStatus::MissingCatalogEntry,
                  "v1-valid wrong S2C wire identity was accepted");

    descriptor = sampleDescriptor(fields, 4);
    descriptor.schema.clientWirePacketId = kP1001ReferencePacketCatalogEntries[5].clientWirePacketId;
    requireStatus(descriptor, CatalogBoundSchemaFingerprintStatus::CatalogIdentityMismatch,
                  "cross-row wire identity was accepted");

    descriptor = sampleDescriptor(fields);
    descriptor.schema.direction = static_cast<PacketDirection>(9);
    requireStatus(descriptor, CatalogBoundSchemaFingerprintStatus::InvalidSchemaV1,
                  "invalid direction was accepted");
    descriptor = sampleDescriptor(fields);
    descriptor.schema.clientWirePacketId = 0;
    requireStatus(descriptor, CatalogBoundSchemaFingerprintStatus::InvalidSchemaV1,
                  "zero wire ID was accepted");
}

void testNoPartialOutputAndMaximum() {
    auto fields = sampleFields();
    auto descriptor = sampleDescriptor(fields);
    std::array<std::uint8_t, kMaxCatalogBoundSchemaCanonicalBytes> full{};
    auto const valid = encodeCanonicalCatalogBoundSchema(descriptor, full);
    require(valid.valid(), "valid encoding for size discovery failed");

    std::array<std::uint8_t, kMaxCatalogBoundSchemaCanonicalBytes> guarded{};
    guarded.fill(0xa5);
    for (auto size : {std::size_t{0}, std::size_t{1}, valid.byteCount - 1}) {
        auto report = encodeCanonicalCatalogBoundSchema(
            descriptor, std::span<std::uint8_t>{guarded}.first(size));
        require(report.status == CatalogBoundSchemaFingerprintStatus::OutputTooSmall,
                "undersized output was accepted");
        require(report.byteCount == 0, "undersized output reported partial bytes");
        require(report.schemaReport.valid() &&
                    report.schemaReport.byteCount == valid.schemaReport.byteCount,
                "undersized output lost the completed inner report");
        require(std::all_of(guarded.begin(), guarded.end(),
                            [](std::uint8_t byte) { return byte == 0xa5; }),
                "undersized encoding modified output");
    }

    std::string const maximumTag(kMaxSchemaTagBytes, 'a');
    std::string const maximumProvenance(kMaxSchemaProvenanceBytes, 'b');
    std::array<SchemaFieldDescriptor, kMaxSchemaFields> maximumFields{};
    for (std::size_t index = 0; index < maximumFields.size(); ++index) {
        maximumFields[index] = {static_cast<std::uint16_t>(index + 1),
                                SchemaWireType::NestedSchema,
                                FieldCardinality::Repeated,
                                maximumTag,
                                maximumTag,
                                maximumTag};
    }
    auto maximum = sampleDescriptor(maximumFields, 1);
    maximum.schema.provenance = {maximumProvenance, maximumProvenance};
    auto const maximumReport = encodeCanonicalCatalogBoundSchema(maximum, full);
    require(maximumReport.valid(), "exact maximum v2 descriptor failed");
    require(maximumReport.schemaReport.byteCount == kMaxSchemaCanonicalBytes,
            "maximum inner size mismatch");
    require(maximumReport.byteCount == kMaxCatalogBoundSchemaCanonicalBytes,
            "maximum outer size mismatch");
}

void testValidationFailuresDoNotWriteOutput() {
    auto fields = sampleFields();
    std::array<std::uint8_t, 256> guarded{};

    auto requireUnchanged = [&](CatalogBoundSchemaDescriptor const& descriptor,
                                CatalogBoundSchemaFingerprintStatus expected,
                                std::string_view message) {
        guarded.fill(0xa5);
        auto const report = encodeCanonicalCatalogBoundSchema(descriptor, guarded);
        require(report.status == expected, message);
        require(report.byteCount == 0, "failed validation reported partial bytes");
        require(std::all_of(guarded.begin(), guarded.end(),
                            [](std::uint8_t byte) { return byte == 0xa5; }),
                "failed validation modified output");
    };

    auto descriptor = sampleDescriptor(fields);
    descriptor.formatVersion = 3;
    requireUnchanged(descriptor, CatalogBoundSchemaFingerprintStatus::InvalidFormatVersion,
                     "outer validation failure status mismatch");

    descriptor = sampleDescriptor(fields);
    descriptor.schema.formatVersion = 2;
    requireUnchanged(descriptor, CatalogBoundSchemaFingerprintStatus::InvalidSchemaV1,
                     "inner validation failure status mismatch");

    descriptor = sampleDescriptor(fields, 4);
    descriptor.schema.clientWirePacketId = 999;
    requireUnchanged(descriptor, CatalogBoundSchemaFingerprintStatus::MissingCatalogEntry,
                     "catalog validation failure status mismatch");
}

void testTrustAndRuntimeBoundaries() {
    static_assert(!std::is_same_v<CatalogBoundSchemaTrust, EvidenceState>);
    static_assert(std::is_same_v<decltype(CatalogBoundSchemaFingerprintResult{}.trust),
                                 std::optional<CatalogBoundSchemaTrust>>);
    static_assert(kMaxCatalogBoundSchemaCanonicalBytes == 52168);
    ProtocolRegistry registry;
    require(!registry.isEnabled(1001), "v2 fingerprint enabled p1001");
    require(!registry.isEnabled(2168), "v2 fingerprint enabled p2168");
    require(kAdapterContracts.empty(), "v2 fingerprint populated production adapters");
    for (auto const& requirement : kP1001BootstrapRequirements) {
        require(requirement.packetIdEvidence == EvidenceState::ReferenceOnly &&
                    requirement.schemaEvidence == EvidenceState::ReferenceOnly,
                "v2 fingerprint promoted bootstrap evidence");
    }
}

} // namespace

void runCatalogBoundSchemaFingerprintTests() {
    testCanonicalBytesAndKnownAnswer();
    testDeterminismAndMutationSensitivity();
    testValidationOrderAndCatalogBinding();
    testNoPartialOutputAndMaximum();
    testValidationFailuresDoNotWriteOutput();
    testTrustAndRuntimeBoundaries();
}

} // namespace magicstar::tests
