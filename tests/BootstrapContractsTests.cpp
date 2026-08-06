#include "MagicStar/PacketAdapters/BootstrapContracts.h"
#include "MagicStar/ProtocolRegistry.h"

#include <array>
#include <cstddef>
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
    require(!registry.isEnabled(kP1001Protocol), "p1001 was enabled by evidence contracts");
    require(kAdapterContracts.empty(), "production adapter rows were added by evidence contracts");
    require(kAdapterRegistry.valid(), "production adapter registry became invalid");
    require(!kZeroPacketRegistry.valid(), "zero packet id entered an adapter registry");
}

} // namespace

void runBootstrapContractsTests() {
    testReportInvariants();
    testDiscoveryAndTargets();
    testAssessmentGates();
    testReportCoverageAndRuntimeInvariants();
}

} // namespace magicstar::tests
