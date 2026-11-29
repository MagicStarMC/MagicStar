#include "MagicStar/PacketAdapters/Common/BootstrapContracts.h"
#include "MagicStar/PacketAdapters/Common/TargetIdentityEvidence.h"
#include "MagicStar/ProtocolRegistry.h"

#include <array>
#include <cstddef>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {

namespace {

using namespace packet_adapters;

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string{message});
    }
}

constexpr AdapterKey c2s1001(PacketId packetId) {
    return {PacketDirection::ClientToServer, {kP1001Protocol, kCanonicalProtocol}, packetId};
}

constexpr AdapterKey s2c1001(PacketId packetId) {
    return {PacketDirection::ServerToClient, {kCanonicalProtocol, kP1001Protocol}, packetId};
}

constexpr ConversionReport exactReport(AdapterKey key) {
    return {
        key,
        ConversionResult::Exact,
        PacketCriticality::Critical,
        ConversionIssue::None,
        4,
        4,
        0,
        0,
        true,
    };
}

constexpr ConversionReport lossyReport(AdapterKey key) {
    return {
        key,
        ConversionResult::Lossy,
        PacketCriticality::NonCritical,
        ConversionIssue::MissingMapping,
        4,
        3,
        1,
        0,
        true,
    };
}

constexpr ConversionReport dropReport(AdapterKey key) {
    return {
        key,
        ConversionResult::Drop,
        PacketCriticality::NonCritical,
        ConversionIssue::NotCovered,
        4,
        0,
        0,
        1,
        false,
    };
}

constexpr ConversionReport unsupportedReport(AdapterKey key) {
    return {
        key,
        ConversionResult::Unsupported,
        PacketCriticality::Critical,
        ConversionIssue::MissingSchema,
        4,
        0,
        0,
        0,
        false,
    };
}

constexpr auto verifiedTarget() {
    auto target = kP1001Target;
    target.identityEvidence = EvidenceState::Verified;
    return target;
}

constexpr auto verifiedGates() {
    std::array<BootstrapGateEvidence, kRequiredBootstrapGates.size()> result{};
    for (std::size_t index = 0; index < result.size(); ++index) {
        result[index] = {kRequiredBootstrapGates[index], EvidenceState::Verified};
    }
    return result;
}

constexpr auto verifiedRequirements() {
    auto result = kP1001BootstrapRequirements;
    for (auto& requirement : result) {
        requirement.packetIdEvidence = EvidenceState::Verified;
        requirement.schemaEvidence = EvidenceState::Verified;
    }
    return result;
}

constexpr auto verifiedReports() {
    std::array<ConversionReport, kP1001BootstrapRequirements.size()> result{};
    for (std::size_t index = 0; index < result.size(); ++index) {
        result[index] = exactReport(kP1001BootstrapRequirements[index].key);
    }
    return result;
}

inline constexpr auto kVerifiedTarget = verifiedTarget();
inline constexpr auto kVerifiedGates = verifiedGates();
inline constexpr auto kVerifiedRequirements = verifiedRequirements();
inline constexpr auto kVerifiedReports = verifiedReports();
inline constexpr BootstrapActivationAssessment kReadyAssessment{
    kVerifiedTarget,
    std::span<BootstrapGateEvidence const>{kVerifiedGates},
    std::span<BootstrapRequirement const>{kVerifiedRequirements},
    std::span<ConversionReport const>{kVerifiedReports},
};

inline constexpr BootstrapActivationAssessment kReferenceAssessment{
    kP1001Target,
    std::span<BootstrapGateEvidence const>{kVerifiedGates},
    std::span<BootstrapRequirement const>{kVerifiedRequirements},
    std::span<ConversionReport const>{kVerifiedReports},
};

inline constexpr BootstrapActivationAssessment kUnknown2640Assessment{
    kMinecraft12640Target,
    std::span<BootstrapGateEvidence const>{kVerifiedGates},
    std::span<BootstrapRequirement const>{kVerifiedRequirements},
    std::span<ConversionReport const>{kVerifiedReports},
};
inline constexpr std::array kZeroPacketContracts{
    AdapterContract{c2s1001(0), ConversionResult::Exact, PacketCriticality::Critical},
};
inline constexpr AdapterRegistry kZeroPacketRegistry{kZeroPacketContracts};
inline constexpr std::array kP2168Contracts{
    AdapterContract{
        {PacketDirection::ClientToServer, {2168, kCanonicalProtocol}, 1},
        ConversionResult::Exact,
        PacketCriticality::Critical,
    },
};
inline constexpr AdapterRegistry kP2168Registry{kP2168Contracts};

static_assert(AdapterRegistry::isValidDirection(PacketDirection::ClientToServer));
static_assert(AdapterRegistry::isValidResult(ConversionResult::Exact));
static_assert(AdapterRegistry::isValidCriticality(PacketCriticality::Critical));
static_assert(AdapterRegistry::isValidPair(
    PacketDirection::ClientToServer,
    ProtocolPair{kP1001Protocol, kCanonicalProtocol}
));
static_assert(AdapterRegistry::isValidKey(c2s1001(1)));
static_assert(!AdapterRegistry::isValidKey(c2s1001(0)));
static_assert(!kZeroPacketRegistry.valid());
static_assert(!kP2168Registry.valid());
static_assert(!AdapterRegistry::isValidPair(
    PacketDirection::ClientToServer,
    ProtocolPair{kCanonicalProtocol, kP1001Protocol}
));
static_assert(kP1001BootstrapRequirements.size() == 13);
static_assert(validRequirementSet(kP1001BootstrapRequirements));
static_assert(kP1001Target.protocol.value() == kP1001Protocol);
static_assert(!kMinecraft12640Target.protocol.has_value());
static_assert(findModernTarget("1.26.30").has_value());
static_assert(findModernTarget("1.26.30")->protocol.value() == kP1001Protocol);
static_assert(findModernTarget("1.26.40").has_value());
static_assert(!findModernTarget("1.26.40")->protocol.has_value());
static_assert(!findModernTarget("1.26.50").has_value());
static_assert(findModernTargetByProtocol(kP1001Protocol).has_value());
static_assert(!findModernTargetByProtocol(1027).has_value());
static_assert(exactReport(c2s1001(1)).valid());
static_assert(exactReport(c2s1001(1)).permitsBootstrap());
static_assert(lossyReport(c2s1001(1)).valid());
static_assert(dropReport(s2c1001(2)).valid());
static_assert(unsupportedReport(s2c1001(2)).valid());
static_assert(kReadyAssessment.ready());
static_assert(kReadyAssessment.evaluate() == BootstrapDecision::Ready);
static_assert(kReferenceAssessment.evaluate() == BootstrapDecision::MissingEvidence);
static_assert(kUnknown2640Assessment.evaluate() == BootstrapDecision::MissingProtocolIdentity);
static_assert(kTargetIdentityEvidenceTable.size() == 2);
static_assert(validTargetIdentityEvidenceTable(kTargetIdentityEvidenceTable));
static_assert(findTargetIdentityEvidenceByVersion("1.26.30.5")->protocol == 1001);
static_assert(findTargetIdentityEvidenceByProtocol(2168)->exactGameVersion == "1.26.40.8");
static_assert(!findTargetIdentityEvidenceByVersion("1.26.30").has_value());
static_assert(!findTargetIdentityEvidenceByProtocol(975).has_value());

void testTargetIdentityEvidenceKnownAnswers() {
    auto const& p1001 = kTargetIdentityEvidenceTable[0];
    require(p1001.exactGameVersion == "1.26.30.5", "p1001 exact version mismatch");
    require(p1001.protocol == 1001, "p1001 protocol mismatch");
    require(
        p1001.archiveSha256 ==
            "ba45398e0a611d570732ffbddbc4d195d0902fd4437cbb9e371dfccb4b290e37",
        "p1001 archive hash mismatch"
    );
    require(
        p1001.executableSha256 ==
            "faab0dd816aa146896c22d15b90effb51d2b27724ab675cd48151c45b42ee7fc",
        "p1001 executable hash mismatch"
    );
    require(p1001.buildId == 46323734, "p1001 Build ID mismatch");
    require(p1001.signerSubject == kMicrosoftCorporationSignerSubject, "p1001 signer mismatch");
    require(
        p1001.signerThumbprint == "AB172913A2960A224809EE8A0C371CD47A079B72",
        "p1001 signer thumbprint mismatch"
    );
    require(p1001.lowerRejectedProtocol == 1000, "p1001 lower control mismatch");
    require(p1001.upperRejectedProtocol == 1002, "p1001 upper control mismatch");
    require(p1001.requestNetworkSettingsPacketsSent == 1, "p1001 request count mismatch");
    require(p1001.loginPacketsSent == 0, "p1001 Login count mismatch");
    require(
        p1001.scope == TargetIdentityEvidenceScope::RequestNetworkSettingsOnlyNoLogin,
        "p1001 scope mismatch"
    );
    require(
        p1001.status
            == TargetIdentityEvidenceStatus::OfficialAssetAndNoLoginIdentityVerified,
        "p1001 provenance status mismatch"
    );

    auto const& p2168 = kTargetIdentityEvidenceTable[1];
    require(p2168.exactGameVersion == "1.26.40.8", "p2168 exact version mismatch");
    require(p2168.protocol == 2168, "p2168 protocol mismatch");
    require(
        p2168.archiveSha256 ==
            "7b649671e1d88f8bd1499c580910f099e27533efc213f9faf5a5c68dd41a77c9",
        "p2168 archive hash mismatch"
    );
    require(
        p2168.executableSha256 ==
            "e7775e636b9fdcbc354823d92d0c22c12738a2141d12557d856744293d258372",
        "p2168 executable hash mismatch"
    );
    require(p2168.buildId == 48609425, "p2168 Build ID mismatch");
    require(p2168.signerSubject == kMicrosoftCorporationSignerSubject, "p2168 signer mismatch");
    require(
        p2168.signerThumbprint == "1D77A9B9E8FE2075D9AD15123257FB90DB0DA4A1",
        "p2168 signer thumbprint mismatch"
    );
    require(p2168.lowerRejectedProtocol == 2167, "p2168 lower control mismatch");
    require(p2168.upperRejectedProtocol == 2169, "p2168 upper control mismatch");
    require(p2168.requestNetworkSettingsPacketsSent == 1, "p2168 request count mismatch");
    require(p2168.loginPacketsSent == 0, "p2168 Login count mismatch");
    require(
        p2168.scope == TargetIdentityEvidenceScope::RequestNetworkSettingsOnlyNoLogin,
        "p2168 scope mismatch"
    );
    require(
        p2168.status
            == TargetIdentityEvidenceStatus::OfficialAssetAndNoLoginIdentityVerified,
        "p2168 provenance status mismatch"
    );

    require(
        findTargetIdentityEvidenceByVersion("1.26.30.5") == std::optional{p1001},
        "exact p1001 version lookup mismatch"
    );
    require(
        findTargetIdentityEvidenceByProtocol(2168) == std::optional{p2168},
        "exact p2168 protocol lookup mismatch"
    );
    require(
        !findTargetIdentityEvidenceByVersion("1.26.30").has_value(),
        "coarse version matched exact identity evidence"
    );
    require(
        !findTargetIdentityEvidenceByVersion("1.26.50.1").has_value(),
        "unknown version matched identity evidence"
    );
    require(
        !findTargetIdentityEvidenceByProtocol(975).has_value(),
        "unknown evidence protocol matched"
    );
}

void testTargetIdentityEvidenceValidation() {
    std::array<TargetIdentityEvidence, 0> const emptyTable{};
    require(!validTargetIdentityEvidenceTable(emptyTable), "empty evidence table accepted");
    std::array const incompleteTable{kTargetIdentityEvidenceTable[0]};
    require(!validTargetIdentityEvidenceTable(incompleteTable), "incomplete evidence table accepted");

    auto malformed = kTargetIdentityEvidenceTable[0];
    malformed.exactGameVersion = "1.26.30";
    require(!validTargetIdentityEvidence(malformed), "coarse evidence version accepted");
    malformed.exactGameVersion = "1.26.30.5.1";
    require(!validTargetIdentityEvidence(malformed), "five-component evidence version accepted");
    malformed.exactGameVersion = "1.26.x.5";
    require(!validTargetIdentityEvidence(malformed), "nonnumeric evidence version accepted");

    malformed = kTargetIdentityEvidenceTable[0];
    malformed.archiveSha256 =
        "ba45398e0a611d570732ffbddbc4d195d0902fd4437cbb9e371dfccb4b290e3";
    require(!validTargetIdentityEvidence(malformed), "63-character archive hash accepted");
    malformed.archiveSha256 =
        "ba45398e0a611d570732ffbddbc4d195d0902fd4437cbb9e371dfccb4b290e370";
    require(!validTargetIdentityEvidence(malformed), "65-character archive hash accepted");
    malformed = kTargetIdentityEvidenceTable[0];
    malformed.executableSha256 =
        "Faab0dd816aa146896c22d15b90effb51d2b27724ab675cd48151c45b42ee7fc";
    require(!validTargetIdentityEvidence(malformed), "uppercase executable hash accepted");

    malformed = kTargetIdentityEvidenceTable[0];
    malformed.signerThumbprint = "AB172913A2960A224809EE8A0C371CD47A079B7";
    require(!validTargetIdentityEvidence(malformed), "39-character thumbprint accepted");
    malformed.signerThumbprint = "AB172913A2960A224809EE8A0C371CD47A079B720";
    require(!validTargetIdentityEvidence(malformed), "41-character thumbprint accepted");
    malformed = kTargetIdentityEvidenceTable[0];
    malformed.signerThumbprint = "aB172913A2960A224809EE8A0C371CD47A079B72";
    require(!validTargetIdentityEvidence(malformed), "lowercase thumbprint accepted");

    malformed = kTargetIdentityEvidenceTable[0];
    malformed.protocol = 0;
    require(!validTargetIdentityEvidence(malformed), "zero protocol accepted");
    malformed.protocol = std::numeric_limits<ProtocolId>::max();
    require(!validTargetIdentityEvidence(malformed), "maximum protocol overflow boundary accepted");
    malformed = kTargetIdentityEvidenceTable[0];
    malformed.buildId = 0;
    require(!validTargetIdentityEvidence(malformed), "zero Build ID accepted");
    malformed = kTargetIdentityEvidenceTable[0];
    malformed.signerSubject = "CN=Microsoft Corporation";
    require(!validTargetIdentityEvidence(malformed), "inexact Microsoft signer accepted");
    malformed = kTargetIdentityEvidenceTable[0];
    malformed.lowerRejectedProtocol = 999;
    require(!validTargetIdentityEvidence(malformed), "nonadjacent lower control accepted");
    malformed = kTargetIdentityEvidenceTable[0];
    malformed.upperRejectedProtocol = 1003;
    require(!validTargetIdentityEvidence(malformed), "nonadjacent upper control accepted");
    malformed = kTargetIdentityEvidenceTable[0];
    malformed.requestNetworkSettingsPacketsSent = 2;
    require(!validTargetIdentityEvidence(malformed), "multiple request packets accepted");
    malformed = kTargetIdentityEvidenceTable[0];
    malformed.loginPacketsSent = 1;
    require(!validTargetIdentityEvidence(malformed), "Login packet accepted in no-Login scope");
    malformed = kTargetIdentityEvidenceTable[0];
    malformed.scope = static_cast<TargetIdentityEvidenceScope>(255);
    require(!validTargetIdentityEvidence(malformed), "invalid evidence scope accepted");
    malformed = kTargetIdentityEvidenceTable[0];
    malformed.status = TargetIdentityEvidenceStatus::Missing;
    require(!validTargetIdentityEvidence(malformed), "missing provenance status accepted");
    malformed.status = static_cast<TargetIdentityEvidenceStatus>(255);
    require(!validTargetIdentityEvidence(malformed), "invalid provenance status accepted");

    auto duplicate = kTargetIdentityEvidenceTable;
    duplicate[1].exactGameVersion = duplicate[0].exactGameVersion;
    require(!validTargetIdentityEvidenceTable(duplicate), "duplicate evidence version accepted");
    duplicate = kTargetIdentityEvidenceTable;
    duplicate[1].protocol = duplicate[0].protocol;
    duplicate[1].lowerRejectedProtocol = duplicate[0].lowerRejectedProtocol;
    duplicate[1].upperRejectedProtocol = duplicate[0].upperRejectedProtocol;
    require(!validTargetIdentityEvidenceTable(duplicate), "duplicate evidence protocol accepted");
    duplicate = kTargetIdentityEvidenceTable;
    duplicate[1].buildId = duplicate[0].buildId;
    require(!validTargetIdentityEvidenceTable(duplicate), "duplicate evidence Build ID accepted");
    duplicate = kTargetIdentityEvidenceTable;
    duplicate[1].archiveSha256 = duplicate[0].archiveSha256;
    require(!validTargetIdentityEvidenceTable(duplicate), "duplicate archive hash accepted");
    duplicate = kTargetIdentityEvidenceTable;
    duplicate[1].executableSha256 = duplicate[0].executableSha256;
    require(!validTargetIdentityEvidenceTable(duplicate), "duplicate executable hash accepted");
}

void testReportInvariants() {
    auto exact = exactReport(c2s1001(1));
    require(exact.valid(), "exact report rejected");
    require(exact.permitsBootstrap(), "exact critical report did not permit bootstrap");

    auto lossy = lossyReport(c2s1001(2));
    require(lossy.valid(), "noncritical lossy report rejected");
    lossy.criticality = PacketCriticality::Critical;
    require(!lossy.valid(), "critical lossy report accepted");

    auto drop = dropReport(s2c1001(3));
    require(drop.valid(), "noncritical drop report rejected");
    drop.criticality = PacketCriticality::Critical;
    require(!drop.valid(), "critical drop report accepted");
    drop = dropReport(s2c1001(3));
    drop.emitted = true;
    require(!drop.valid(), "drop report with output accepted");

    auto unsupported = unsupportedReport(s2c1001(4));
    require(unsupported.valid(), "unsupported report rejected");
    unsupported.issue = ConversionIssue::None;
    require(!unsupported.valid(), "unsupported report without blocker accepted");

    auto malformed = exactReport(c2s1001(5));
    malformed.issue = ConversionIssue::MissingSchema;
    require(!malformed.valid(), "exact report with issue accepted");
    malformed = exactReport(c2s1001(5));
    malformed.key.sourcePacketId = 0;
    require(!malformed.valid(), "zero packet id accepted");
    malformed = exactReport(c2s1001(5));
    malformed.outputLength = kMaxConversionBytes + 1;
    require(!malformed.valid(), "oversized conversion report accepted");
    malformed = exactReport(c2s1001(5));
    malformed.key = {PacketDirection::ClientToServer, {766, kCanonicalProtocol}, 5};
    require(!malformed.valid(), "p766 conversion report accepted");
    malformed = exactReport(c2s1001(5));
    malformed.issue = static_cast<ConversionIssue>(255);
    require(!malformed.valid(), "invalid issue enum accepted");
    malformed = exactReport(c2s1001(5));
    malformed.result = static_cast<ConversionResult>(255);
    require(!malformed.valid(), "invalid conversion result accepted");
    malformed = exactReport(c2s1001(5));
    malformed.criticality = static_cast<PacketCriticality>(255);
    require(!malformed.valid(), "invalid criticality accepted");
    malformed = exactReport(c2s1001(5));
    malformed.key.direction = static_cast<PacketDirection>(255);
    require(!malformed.valid(), "invalid packet direction accepted");

    auto emptyOutput = exactReport(c2s1001(5));
    emptyOutput.outputLength = 0;
    require(emptyOutput.valid(), "explicit empty exact output is not a valid report");
    require(!emptyOutput.permitsBootstrap(), "empty bootstrap output was accepted");
    auto emptyInput = exactReport(c2s1001(5));
    emptyInput.inputLength = 0;
    require(emptyInput.valid(), "explicit empty exact input is not a valid report");
    require(!emptyInput.permitsBootstrap(), "empty bootstrap input was accepted");

    auto p944 = exactReport({PacketDirection::ClientToServer, {944, kCanonicalProtocol}, 1});
    require(p944.valid(), "legal p944 report rejected by generic report validation");
    require(!p944.permitsBootstrap(), "p944 report authorized the p1001 bootstrap gate");

    auto native = exactReport({PacketDirection::ClientToServer, {975, 975}, 1});
    require(!native.valid(), "native p975 report entered the adapter contract layer");
}

void testDiscoveryAndTargets() {
    auto p1001 = findModernTarget("1.26.30");
    require(p1001.has_value(), "1.26.30 target not discoverable");
    require(p1001->protocol == std::optional<ProtocolId>{kP1001Protocol}, "p1001 identity mismatch");
    require(
        p1001->identityEvidence == EvidenceState::ReferenceOnly,
        "p1001 reference evidence state changed"
    );

    auto p2640 = findModernTarget("1.26.40");
    require(p2640.has_value(), "1.26.40 discovery record missing");
    require(!p2640->protocol.has_value(), "26.40 received a guessed protocol id");
    require(!findModernTargetByProtocol(1027).has_value(), "guessed 26.40 protocol was accepted");

    auto guessed = *p2640;
    guessed.protocol = 1027;
    BootstrapActivationAssessment assessment{
        guessed,
        std::span<BootstrapGateEvidence const>{kVerifiedGates},
        std::span<BootstrapRequirement const>{kVerifiedRequirements},
        std::span<ConversionReport const>{kVerifiedReports},
    };
    require(
        assessment.evaluate() == BootstrapDecision::InvalidTarget,
        "guessed 26.40 protocol did not fail closed"
    );

    auto disguisedP944 = kVerifiedTarget;
    disguisedP944.protocol = 944;
    assessment.target = disguisedP944;
    require(
        assessment.evaluate() == BootstrapDecision::InvalidTarget,
        "p944 was accepted as the 1.26.30 target"
    );

    auto invalidRelease = kVerifiedTarget;
    invalidRelease.release = static_cast<TargetRelease>(255);
    assessment.target = invalidRelease;
    require(
        assessment.evaluate() == BootstrapDecision::InvalidTarget,
        "invalid target release enum accepted"
    );
}

void testAssessmentGates() {
    require(!kReferenceAssessment.ready(), "reference-only p1001 unexpectedly activated");
    require(
        kReferenceAssessment.evaluate() == BootstrapDecision::MissingEvidence,
        "reference-only p1001 returned the wrong decision"
    );
    require(
        kUnknown2640Assessment.evaluate() == BootstrapDecision::MissingProtocolIdentity,
        "26.40 did not fail at protocol identity"
    );
    require(kReadyAssessment.ready(), "fully verified synthetic p1001 assessment blocked");

    auto gates = kVerifiedGates;
    gates[0].kind = gates[1].kind;
    BootstrapActivationAssessment duplicateGates{
        kVerifiedTarget,
        std::span<BootstrapGateEvidence const>{gates},
        std::span<BootstrapRequirement const>{kVerifiedRequirements},
        std::span<ConversionReport const>{kVerifiedReports},
    };
    require(
        duplicateGates.evaluate() == BootstrapDecision::InvalidEvidence,
        "duplicate bootstrap gate accepted"
    );

    gates = kVerifiedGates;
    gates[0].kind = static_cast<BootstrapGateKind>(255);
    BootstrapActivationAssessment invalidGateKind{
        kVerifiedTarget,
        std::span<BootstrapGateEvidence const>{gates},
        std::span<BootstrapRequirement const>{kVerifiedRequirements},
        std::span<ConversionReport const>{kVerifiedReports},
    };
    require(
        invalidGateKind.evaluate() == BootstrapDecision::InvalidEvidence,
        "invalid bootstrap gate enum accepted"
    );

    gates = kVerifiedGates;
    gates[0].state = static_cast<EvidenceState>(255);
    BootstrapActivationAssessment invalidGateState{
        kVerifiedTarget,
        std::span<BootstrapGateEvidence const>{gates},
        std::span<BootstrapRequirement const>{kVerifiedRequirements},
        std::span<ConversionReport const>{kVerifiedReports},
    };
    require(
        invalidGateState.evaluate() == BootstrapDecision::InvalidEvidence,
        "invalid bootstrap evidence state accepted"
    );

    auto missingGate = kVerifiedGates;
    BootstrapActivationAssessment fewerGates{
        kVerifiedTarget,
        std::span<BootstrapGateEvidence const>{missingGate}.first(missingGate.size() - 1),
        std::span<BootstrapRequirement const>{kVerifiedRequirements},
        std::span<ConversionReport const>{kVerifiedReports},
    };
    require(
        fewerGates.evaluate() == BootstrapDecision::MissingEvidence,
        "missing bootstrap gate accepted"
    );

    auto requirements = kVerifiedRequirements;
    requirements[0].schemaEvidence = EvidenceState::ReferenceOnly;
    BootstrapActivationAssessment referenceRequirement{
        kVerifiedTarget,
        std::span<BootstrapGateEvidence const>{kVerifiedGates},
        std::span<BootstrapRequirement const>{requirements},
        std::span<ConversionReport const>{kVerifiedReports},
    };
    require(
        referenceRequirement.evaluate() == BootstrapDecision::MissingEvidence,
        "reference-only requirement accepted"
    );

    requirements = kVerifiedRequirements;
    requirements[0].key = requirements[1].key;
    BootstrapActivationAssessment duplicateRequirements{
        kVerifiedTarget,
        std::span<BootstrapGateEvidence const>{kVerifiedGates},
        std::span<BootstrapRequirement const>{requirements},
        std::span<ConversionReport const>{kVerifiedReports},
    };
    require(
        duplicateRequirements.evaluate() == BootstrapDecision::InvalidEvidence,
        "duplicate bootstrap requirement accepted"
    );

    auto shortRequirements = std::array{requirements[0]};
    BootstrapActivationAssessment incomplete{
        kVerifiedTarget,
        std::span<BootstrapGateEvidence const>{kVerifiedGates},
        std::span<BootstrapRequirement const>{shortRequirements},
        std::span<ConversionReport const>{kVerifiedReports},
    };
    require(
        incomplete.evaluate() == BootstrapDecision::IncompleteCoverage,
        "incomplete requirement catalog accepted"
    );
}

void testReportCoverageAndRuntimeInvariants() {
    auto reports = kVerifiedReports;
    reports[0] = lossyReport(reports[0].key);
    BootstrapActivationAssessment lossyAssessment{
        kVerifiedTarget,
        std::span<BootstrapGateEvidence const>{kVerifiedGates},
        std::span<BootstrapRequirement const>{kVerifiedRequirements},
        std::span<ConversionReport const>{reports},
    };
    require(
        lossyAssessment.evaluate() == BootstrapDecision::UnsafeConversion,
        "lossy bootstrap report accepted"
    );

    reports = kVerifiedReports;
    reports[0].key = reports[1].key;
    BootstrapActivationAssessment duplicateReports{
        kVerifiedTarget,
        std::span<BootstrapGateEvidence const>{kVerifiedGates},
        std::span<BootstrapRequirement const>{kVerifiedRequirements},
        std::span<ConversionReport const>{reports},
    };
    require(
        duplicateReports.evaluate() == BootstrapDecision::InvalidReports,
        "duplicate conversion report accepted"
    );

    ProtocolRegistry registry;
    require(registry.isKnown(kP1001Protocol), "p1001 disappeared from the protocol registry");
    require(!registry.isEnabled(kP1001Protocol), "p1001 was enabled by evidence contracts");
    require(registry.isKnown(2168), "p2168 disappeared from the protocol registry");
    require(!registry.isEnabled(2168), "p2168 was enabled by evidence contracts");
    require(
        kP1001Target.identityEvidence == EvidenceState::ReferenceOnly,
        "p1001 bootstrap identity evidence changed"
    );
    require(
        !kMinecraft12640Target.protocol.has_value(),
        "1.26.40 bootstrap target received a protocol"
    );
    require(
        !findModernTargetByProtocol(2168).has_value(),
        "p2168 entered modern bootstrap discovery"
    );
    require(
        kReferenceAssessment.evaluate() == BootstrapDecision::MissingEvidence,
        "p1001 bootstrap assessment decision changed"
    );
    require(
        kUnknown2640Assessment.evaluate() == BootstrapDecision::MissingProtocolIdentity,
        "1.26.40 bootstrap assessment decision changed"
    );
    require(kAdapterContracts.empty(), "production adapter rows were added by evidence contracts");
    require(kAdapterRegistry.valid(), "production adapter registry became invalid");
    require(!kP2168Registry.valid(), "p2168 adapter contract became valid");
    require(!kZeroPacketRegistry.valid(), "zero packet id entered an adapter registry");
}

} // namespace

void runBootstrapContractsTests() {
    testTargetIdentityEvidenceKnownAnswers();
    testTargetIdentityEvidenceValidation();
    testReportInvariants();
    testDiscoveryAndTargets();
    testAssessmentGates();
    testReportCoverageAndRuntimeInvariants();
}

} // namespace magicstar::tests
