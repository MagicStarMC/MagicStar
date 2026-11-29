#include "MagicStar/PacketAdapters/Common/CaptureManifest.h"
#include "MagicStar/ProtocolRegistry.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {

namespace {

using namespace packet_adapters;

constexpr std::size_t kRequirementCount = kP1001BootstrapRequirements.size();

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string{message});
    }
}

struct ManifestFixtureSet {
    std::array<CaptureManifestEntry, kRequirementCount> entries{};
    std::array<FixtureEnvelope, kRequirementCount> fixtures{};
};

ManifestFixtureSet makeManifestFixtures(bool includeWirePayload = true) {
    ManifestFixtureSet result{};
    for (std::size_t index = 0; index < kRequirementCount; ++index) {
        auto const& key = kP1001BootstrapRequirements[index].key;
        result.entries[index] = {key, index};

        auto& fixture = result.fixtures[index];
        fixture.schemaVersion = kFixtureSchemaVersion;
        fixture.sourceKind = FixtureSourceKind::CapturedRedacted;
        fixture.sourceId = "review-capture";
        fixture.sourceBuild = "local-test-build";
        fixture.clientProtocol = kP1001Protocol;
        fixture.canonicalProtocol = kCanonicalProtocol;
        fixture.direction = key.direction;
        fixture.protocols = key.protocols;
        fixture.packetId = key.direction == PacketDirection::ClientToServer
            ? key.sourcePacketId
            : static_cast<PacketId>(1000 + index);
        fixture.packetName = "review-packet-" + std::to_string(index);
        fixture.compression = FixtureCompression::Uncompressed;

        if (includeWirePayload) {
            fixture.redaction = FixtureRedaction::PayloadRedacted;
            fixture.payload = {
                static_cast<std::uint8_t>(0x10 + index),
                static_cast<std::uint8_t>(0x40 + index),
            };
            fixture.rawLength = static_cast<std::uint32_t>(fixture.payload.size());
            fixture.encodedLength = fixture.rawLength;
            fixture.payloadSha256 = sha256Hex(fixture.payload);
        } else {
            fixture.redaction = FixtureRedaction::MetadataOnly;
        }
    }
    return result;
}

P1001CaptureManifest manifest(ManifestFixtureSet const& set) {
    return {kP1001Target, set.entries, set.fixtures};
}

void makeMetadataOnly(FixtureEnvelope& fixture) {
    fixture.redaction = FixtureRedaction::MetadataOnly;
    fixture.rawLength = 0;
    fixture.encodedLength = 0;
    fixture.payloadSha256.clear();
    fixture.payload.clear();
}

void requireStatus(
    CaptureManifestResult const& result,
    CaptureManifestStatus expected,
    std::string_view message
) {
    require(result.status == expected, message);
}

constexpr CaptureManifestResult kReviewResult{
    CaptureManifestStatus::ValidForReview,
    kNoCaptureManifestEntryIndex,
    FixtureValidation::Valid,
    13,
    13,
};
constexpr CaptureManifestResult kMissingWireResult{
    CaptureManifestStatus::MissingWirePayload,
    0,
    FixtureValidation::Valid,
    13,
    0,
};
static_assert(kReviewResult.structurallyValid());
static_assert(kReviewResult.validForReview());
static_assert(kMissingWireResult.structurallyValid());
static_assert(!kMissingWireResult.validForReview());
static_assert(!CaptureManifestResult{}.structurallyValid());
static_assert(kNoCaptureManifestEntryIndex == static_cast<std::size_t>(-1));

void testValidAndMissingWireManifests() {
    auto retained = makeManifestFixtures();
    auto result = manifest(retained).validate();
    requireStatus(result, CaptureManifestStatus::ValidForReview, "valid retained manifest rejected");
    require(result.structurallyValid(), "valid retained manifest was not structurally valid");
    require(result.validForReview(), "valid retained manifest was not reviewable");
    require(result.coveredRequirementCount == 13, "valid manifest coverage count mismatch");
    require(result.wirePayloadCount == 13, "valid manifest wire count mismatch");
    require(
        result.entryIndex == kNoCaptureManifestEntryIndex,
        "valid manifest reported an entry failure"
    );

    auto metadataOnly = makeManifestFixtures(false);
    result = manifest(metadataOnly).validate();
    requireStatus(
        result,
        CaptureManifestStatus::MissingWirePayload,
        "metadata-only manifest did not report missing wire payload"
    );
    require(result.structurallyValid(), "metadata-only manifest was structurally invalid");
    require(!result.validForReview(), "metadata-only manifest was accepted for review");
    require(result.entryIndex == 0, "metadata-only manifest did not report first missing entry");
    require(result.coveredRequirementCount == 13, "metadata-only coverage count mismatch");
    require(result.wirePayloadCount == 0, "metadata-only manifest reported wire payloads");

    auto mixed = makeManifestFixtures();
    makeMetadataOnly(mixed.fixtures[3]);
    result = manifest(mixed).validate();
    requireStatus(result, CaptureManifestStatus::MissingWirePayload, "mixed manifest accepted");
    require(result.entryIndex == 3, "mixed manifest reported the wrong missing wire entry");
    require(result.wirePayloadCount == 12, "mixed manifest wire count mismatch");
}

void testExactTargetRequired() {
    auto set = makeManifestFixtures();
    auto target = kP1001Target;
    target.identityEvidence = EvidenceState::Verified;
    requireStatus(
        P1001CaptureManifest{target, set.entries, set.fixtures}.validate(),
        CaptureManifestStatus::InvalidTarget,
        "caller-promoted target evidence was accepted"
    );
    requireStatus(
        P1001CaptureManifest{kMinecraft12640Target, set.entries, set.fixtures}.validate(),
        CaptureManifestStatus::InvalidTarget,
        "1.26.40 target was accepted"
    );
    auto guessed = kMinecraft12640Target;
    guessed.protocol = 1027;
    requireStatus(
        P1001CaptureManifest{guessed, set.entries, set.fixtures}.validate(),
        CaptureManifestStatus::InvalidTarget,
        "guessed 1.26.40 protocol was accepted"
    );
}

void testRequirementCoverage() {
    auto const emptyResult = P1001CaptureManifest{kP1001Target, {}, {}}.validate();
    requireStatus(
        emptyResult,
        CaptureManifestStatus::IncompleteCoverage,
        "empty manifest was accepted"
    );
    require(emptyResult.coveredRequirementCount == 0, "empty manifest coverage was not zero");

    auto set = makeManifestFixtures();
    set.entries[2].requirementKey.sourcePacketId = 0;
    auto result = manifest(set).validate();
    requireStatus(result, CaptureManifestStatus::InvalidEntry, "invalid requirement key accepted");
    require(result.entryIndex == 2, "invalid requirement index mismatch");

    set = makeManifestFixtures();
    set.entries[2].requirementKey.sourcePacketId = 999;
    result = manifest(set).validate();
    requireStatus(
        result,
        CaptureManifestStatus::UnexpectedRequirement,
        "unknown requirement key accepted"
    );
    require(result.entryIndex == 2, "unknown requirement index mismatch");

    set = makeManifestFixtures();
    set.entries[2].requirementKey = set.entries[1].requirementKey;
    result = manifest(set).validate();
    requireStatus(
        result,
        CaptureManifestStatus::DuplicateRequirement,
        "duplicate requirement accepted"
    );
    require(result.entryIndex == 2, "duplicate requirement index mismatch");

    set = makeManifestFixtures();
    P1001CaptureManifest incomplete{
        kP1001Target,
        std::span<CaptureManifestEntry const>{set.entries}.first(kRequirementCount - 1),
        std::span<FixtureEnvelope const>{set.fixtures}.first(kRequirementCount - 1),
    };
    result = incomplete.validate();
    requireStatus(result, CaptureManifestStatus::IncompleteCoverage, "incomplete coverage accepted");
    require(result.coveredRequirementCount == 12, "incomplete coverage count mismatch");
}

void testFixtureMapping() {
    auto set = makeManifestFixtures();
    P1001CaptureManifest mismatch{
        kP1001Target,
        set.entries,
        std::span<FixtureEnvelope const>{set.fixtures}.first(kRequirementCount - 1),
    };
    auto result = mismatch.validate();
    requireStatus(
        result,
        CaptureManifestStatus::FixtureCountMismatch,
        "fixture count mismatch accepted"
    );

    set = makeManifestFixtures();
    set.entries[4].fixtureIndex = kRequirementCount;
    result = manifest(set).validate();
    requireStatus(result, CaptureManifestStatus::InvalidEntry, "out-of-range fixture index accepted");
    require(result.entryIndex == 4, "out-of-range fixture index reported wrong entry");

    set = makeManifestFixtures();
    set.entries[4].fixtureIndex = set.entries[3].fixtureIndex;
    result = manifest(set).validate();
    requireStatus(result, CaptureManifestStatus::DuplicateFixture, "duplicate fixture index accepted");
    require(result.entryIndex == 4, "duplicate fixture index reported wrong entry");
}

void testInvalidFixturesPreserveValidation() {
    auto set = makeManifestFixtures();
    set.fixtures[1].payloadSha256.assign(64, '0');
    auto result = manifest(set).validate();
    requireStatus(result, CaptureManifestStatus::InvalidFixture, "invalid hash fixture accepted");
    require(result.entryIndex == 1, "invalid hash reported wrong entry");
    require(result.fixtureValidation == FixtureValidation::InvalidHash, "invalid hash detail lost");

    set = makeManifestFixtures();
    set.fixtures[2].packetName = "secret-field";
    result = manifest(set).validate();
    requireStatus(result, CaptureManifestStatus::InvalidFixture, "forbidden marker fixture accepted");
    require(result.entryIndex == 2, "forbidden marker reported wrong entry");
    require(
        result.fixtureValidation == FixtureValidation::ForbiddenMarker,
        "forbidden marker detail lost"
    );

    set = makeManifestFixtures();
    ++set.fixtures[3].rawLength;
    result = manifest(set).validate();
    requireStatus(result, CaptureManifestStatus::InvalidFixture, "invalid length fixture accepted");
    require(result.entryIndex == 3, "invalid length reported wrong entry");
    require(
        result.fixtureValidation == FixtureValidation::InvalidLength,
        "invalid length detail lost"
    );
}

void testFixtureContractMatching() {
    auto set = makeManifestFixtures();
    set.fixtures[0].clientProtocol = 944;
    set.fixtures[0].protocols = {944, kCanonicalProtocol};
    auto result = manifest(set).validate();
    requireStatus(
        result,
        CaptureManifestStatus::InvalidEntry,
        "client protocol and pair mismatch accepted"
    );
    require(result.entryIndex == 0, "client protocol mismatch reported wrong entry");

    set = makeManifestFixtures();
    set.fixtures[0].direction = PacketDirection::ServerToClient;
    set.fixtures[0].protocols = {kCanonicalProtocol, kP1001Protocol};
    result = manifest(set).validate();
    requireStatus(result, CaptureManifestStatus::InvalidEntry, "fixture direction mismatch accepted");
    require(result.entryIndex == 0, "direction mismatch reported wrong entry");

    set = makeManifestFixtures();
    ++set.fixtures[0].packetId;
    result = manifest(set).validate();
    requireStatus(result, CaptureManifestStatus::InvalidEntry, "C2S packet ID mismatch accepted");
    require(result.entryIndex == 0, "C2S packet ID mismatch reported wrong entry");

    set = makeManifestFixtures();
    auto const firstS2c = 4u;
    require(
        set.fixtures[firstS2c].packetId
            != set.entries[firstS2c].requirementKey.sourcePacketId,
        "S2C test fixture did not use a distinct client wire ID"
    );
    result = manifest(set).validate();
    requireStatus(
        result,
        CaptureManifestStatus::ValidForReview,
        "distinct S2C client wire IDs were rejected"
    );

    set.fixtures[firstS2c].packetId = set.fixtures[0].packetId;
    result = manifest(set).validate();
    requireStatus(
        result,
        CaptureManifestStatus::ValidForReview,
        "same packet ID in opposite directions was rejected"
    );

    set = makeManifestFixtures();
    set.fixtures[5].packetId = set.fixtures[4].packetId;
    result = manifest(set).validate();
    requireStatus(
        result,
        CaptureManifestStatus::DuplicateWirePacket,
        "duplicate same-direction wire packet accepted"
    );
    require(result.entryIndex == 5, "duplicate wire packet reported wrong entry");
}

void testProvenanceAndProductionInvariants() {
    auto set = makeManifestFixtures();
    set.fixtures[6].sourceId = "other-capture";
    auto result = manifest(set).validate();
    requireStatus(
        result,
        CaptureManifestStatus::InconsistentProvenance,
        "source ID mismatch accepted"
    );
    require(result.entryIndex == 6, "source ID mismatch reported wrong entry");

    set = makeManifestFixtures();
    set.fixtures[7].sourceBuild = "other-local-build";
    result = manifest(set).validate();
    requireStatus(
        result,
        CaptureManifestStatus::InconsistentProvenance,
        "source build mismatch accepted"
    );
    require(result.entryIndex == 7, "source build mismatch reported wrong entry");

    ProtocolRegistry registry;
    require(!registry.isEnabled(kP1001Protocol), "p1001 was enabled by capture evidence");
    require(kAdapterContracts.empty(), "capture evidence populated production adapter contracts");
    require(
        kP1001Target.identityEvidence == EvidenceState::ReferenceOnly,
        "p1001 target evidence was promoted"
    );
    for (auto const& requirement : kP1001BootstrapRequirements) {
        require(
            requirement.packetIdEvidence == EvidenceState::ReferenceOnly,
            "packet ID evidence was promoted"
        );
        require(
            requirement.schemaEvidence == EvidenceState::ReferenceOnly,
            "schema evidence was promoted"
        );
    }
}

} // namespace

void runCaptureManifestTests() {
    testValidAndMissingWireManifests();
    testExactTargetRequired();
    testRequirementCoverage();
    testFixtureMapping();
    testInvalidFixturesPreserveValidation();
    testFixtureContractMatching();
    testProvenanceAndProductionInvariants();
}

} // namespace magicstar::tests
