#pragma once

#include "MagicStar/PacketAdapters/Common/AdapterContract.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace magicstar::packet_adapters {

inline constexpr ProtocolId kCanonicalProtocol = 975;
inline constexpr ProtocolId kP1001Protocol = 1001;
inline constexpr std::uint32_t kMaxConversionBytes = 1U << 20;

enum class TargetRelease : std::uint8_t {
    Minecraft1_26_30,
    Minecraft1_26_40,
};

enum class EvidenceState : std::uint8_t {
    Missing,
    ReferenceOnly,
    Verified,
};

enum class BootstrapGateKind : std::uint8_t {
    ProtocolIdentity,
    PacketIdMap,
    SchemaDiff,
    GoldenRoundTrip,
    RequiredCoverage,
    HookAbi,
};

enum class ConversionIssue : std::uint8_t {
    None,
    MissingSchema,
    MissingMapping,
    InvalidEnum,
    InvalidLength,
    UnsupportedCompression,
    NotCovered,
    HookUnavailable,
};

enum class BootstrapDecision : std::uint8_t {
    Ready,
    InvalidTarget,
    MissingProtocolIdentity,
    MissingEvidence,
    InvalidEvidence,
    InvalidReports,
    IncompleteCoverage,
    UnsafeConversion,
};

[[nodiscard]] constexpr bool isP1001Key(AdapterKey const& key) noexcept {
    return (key.direction == PacketDirection::ClientToServer
            && key.protocols == ProtocolPair{kP1001Protocol, kCanonicalProtocol})
        || (key.direction == PacketDirection::ServerToClient
            && key.protocols == ProtocolPair{kCanonicalProtocol, kP1001Protocol});
}

struct ConversionReport {
    AdapterKey key{};
    ConversionResult result{ConversionResult::Unsupported};
    PacketCriticality criticality{PacketCriticality::Critical};
    ConversionIssue issue{ConversionIssue::NotCovered};
    std::uint32_t inputLength{};
    std::uint32_t outputLength{};
    std::uint32_t lossyFieldCount{};
    std::uint32_t droppedFieldCount{};
    bool emitted{};

    [[nodiscard]] constexpr bool valid() const noexcept {
        if (!AdapterRegistry::isValidKey(key) || key.sourcePacketId == 0
            || !AdapterRegistry::isValidResult(result)
            || !AdapterRegistry::isValidCriticality(criticality)
            || !isValidIssue(issue) || inputLength > kMaxConversionBytes
            || outputLength > kMaxConversionBytes) {
            return false;
        }
        if (!emitted && outputLength != 0) {
            return false;
        }

        switch (result) {
        case ConversionResult::Exact:
            return issue == ConversionIssue::None && emitted && lossyFieldCount == 0
                && droppedFieldCount == 0;
        case ConversionResult::Lossy:
            return criticality == PacketCriticality::NonCritical && issue != ConversionIssue::None
                && emitted && (lossyFieldCount != 0 || droppedFieldCount != 0);
        case ConversionResult::Drop:
            return criticality == PacketCriticality::NonCritical && issue != ConversionIssue::None
                && !emitted && outputLength == 0 && droppedFieldCount != 0;
        case ConversionResult::Unsupported:
            return issue != ConversionIssue::None && !emitted && outputLength == 0
                && lossyFieldCount == 0 && droppedFieldCount == 0;
        }
        return false;
    }

    [[nodiscard]] constexpr bool permitsBootstrap() const noexcept {
        return valid() && isP1001Key(key) && result == ConversionResult::Exact
            && criticality == PacketCriticality::Critical && inputLength != 0 && outputLength != 0;
    }

private:
    [[nodiscard]] static constexpr bool isValidIssue(ConversionIssue value) noexcept {
        switch (value) {
        case ConversionIssue::None:
        case ConversionIssue::MissingSchema:
        case ConversionIssue::MissingMapping:
        case ConversionIssue::InvalidEnum:
        case ConversionIssue::InvalidLength:
        case ConversionIssue::UnsupportedCompression:
        case ConversionIssue::NotCovered:
        case ConversionIssue::HookUnavailable:
            return true;
        }
        return false;
    }
};

struct BootstrapTarget {
    TargetRelease release{};
    std::string_view gameVersion{};
    std::optional<ProtocolId> protocol{};
    ProtocolId canonicalProtocol{kCanonicalProtocol};
    EvidenceState identityEvidence{EvidenceState::Missing};

    constexpr bool operator==(BootstrapTarget const&) const = default;
};

struct BootstrapGateEvidence {
    BootstrapGateKind kind{};
    EvidenceState state{EvidenceState::Missing};

    constexpr bool operator==(BootstrapGateEvidence const&) const = default;
};

struct BootstrapRequirement {
    AdapterKey key{};
    EvidenceState packetIdEvidence{EvidenceState::Missing};
    EvidenceState schemaEvidence{EvidenceState::Missing};

    constexpr bool operator==(BootstrapRequirement const&) const = default;
};

inline constexpr BootstrapTarget kP1001Target{
    TargetRelease::Minecraft1_26_30,
    "1.26.30",
    kP1001Protocol,
    kCanonicalProtocol,
    EvidenceState::ReferenceOnly,
};

inline constexpr BootstrapTarget kMinecraft12640Target{
    TargetRelease::Minecraft1_26_40,
    "1.26.40",
    std::nullopt,
    kCanonicalProtocol,
    EvidenceState::Missing,
};

inline constexpr std::array<BootstrapTarget, 2> kModernTargets{{kP1001Target, kMinecraft12640Target}};

[[nodiscard]] constexpr std::optional<BootstrapTarget> findModernTarget(
    std::string_view gameVersion
) noexcept {
    for (auto const& target : kModernTargets) {
        if (target.gameVersion == gameVersion) {
            return target;
        }
    }
    return std::nullopt;
}

[[nodiscard]] constexpr std::optional<BootstrapTarget> findModernTargetByProtocol(
    ProtocolId protocol
) noexcept {
    for (auto const& target : kModernTargets) {
        if (target.protocol.has_value() && target.protocol.value() == protocol) {
            return target;
        }
    }
    return std::nullopt;
}

inline constexpr std::array<BootstrapGateKind, 6> kRequiredBootstrapGates{{
    BootstrapGateKind::ProtocolIdentity,
    BootstrapGateKind::PacketIdMap,
    BootstrapGateKind::SchemaDiff,
    BootstrapGateKind::GoldenRoundTrip,
    BootstrapGateKind::RequiredCoverage,
    BootstrapGateKind::HookAbi,
}};

// IDs/order are reference hypotheses only; every row starts unverified by policy.
inline constexpr std::array<BootstrapRequirement, 13> kP1001BootstrapRequirements{{
    {{PacketDirection::ClientToServer, {1001, 975}, 1}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
    {{PacketDirection::ClientToServer, {1001, 975}, 8}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
    {{PacketDirection::ClientToServer, {1001, 975}, 84}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
    {{PacketDirection::ClientToServer, {1001, 975}, 193}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 2}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 6}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 7}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 11}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 82}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 83}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 122}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 143}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 162}, EvidenceState::ReferenceOnly, EvidenceState::ReferenceOnly},
}};

[[nodiscard]] constexpr bool isValidEvidenceState(EvidenceState value) noexcept {
    switch (value) {
    case EvidenceState::Missing:
    case EvidenceState::ReferenceOnly:
    case EvidenceState::Verified:
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool isValidGateKind(BootstrapGateKind value) noexcept {
    switch (value) {
    case BootstrapGateKind::ProtocolIdentity:
    case BootstrapGateKind::PacketIdMap:
    case BootstrapGateKind::SchemaDiff:
    case BootstrapGateKind::GoldenRoundTrip:
    case BootstrapGateKind::RequiredCoverage:
    case BootstrapGateKind::HookAbi:
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool validRequirement(BootstrapRequirement const& requirement) noexcept {
    return isP1001Key(requirement.key) && requirement.key.sourcePacketId != 0
        && isValidEvidenceState(requirement.packetIdEvidence)
        && isValidEvidenceState(requirement.schemaEvidence);
}

[[nodiscard]] constexpr bool validRequirementSet(
    std::span<BootstrapRequirement const> requirements
) noexcept {
    for (std::size_t index = 0; index < requirements.size(); ++index) {
        if (!validRequirement(requirements[index])) {
            return false;
        }
        for (std::size_t previous = 0; previous < index; ++previous) {
            if (requirements[previous].key == requirements[index].key) {
                return false;
            }
        }
    }
    return true;
}

[[nodiscard]] constexpr bool validReportSet(std::span<ConversionReport const> reports) noexcept {
    for (std::size_t index = 0; index < reports.size(); ++index) {
        if (!reports[index].valid()) {
            return false;
        }
        for (std::size_t previous = 0; previous < index; ++previous) {
            if (reports[previous].key == reports[index].key) {
                return false;
            }
        }
    }
    return true;
}

[[nodiscard]] constexpr bool isCanonicalRequirementSet(
    std::span<BootstrapRequirement const> requirements
) noexcept {
    if (requirements.size() != kP1001BootstrapRequirements.size()) {
        return false;
    }
    for (auto const& expected : kP1001BootstrapRequirements) {
        bool found = false;
        for (auto const& actual : requirements) {
            if (actual.key == expected.key) {
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

struct BootstrapActivationAssessment {
    BootstrapTarget target{};
    std::span<BootstrapGateEvidence const> gates{};
    std::span<BootstrapRequirement const> requirements{};
    std::span<ConversionReport const> reports{};

    [[nodiscard]] constexpr BootstrapDecision evaluate() const noexcept {
        if (!isValidTarget()) {
            return BootstrapDecision::InvalidTarget;
        }
        if (target.release == TargetRelease::Minecraft1_26_40) {
            return BootstrapDecision::MissingProtocolIdentity;
        }
        if (!target.protocol.has_value() || target.protocol.value() != kP1001Protocol) {
            return BootstrapDecision::MissingProtocolIdentity;
        }
        if (target.identityEvidence != EvidenceState::Verified) {
            return BootstrapDecision::MissingEvidence;
        }
        auto const gateDecision = evaluateGates();
        if (gateDecision != BootstrapDecision::Ready) {
            return gateDecision;
        }
        if (!validRequirementSet(requirements)) {
            return BootstrapDecision::InvalidEvidence;
        }
        if (!isCanonicalRequirementSet(requirements)) {
            return BootstrapDecision::IncompleteCoverage;
        }
        for (auto const& requirement : requirements) {
            if (requirement.packetIdEvidence != EvidenceState::Verified
                || requirement.schemaEvidence != EvidenceState::Verified) {
                return BootstrapDecision::MissingEvidence;
            }
        }
        if (!validReportSet(reports)) {
            return BootstrapDecision::InvalidReports;
        }
        if (reports.size() != requirements.size()) {
            return BootstrapDecision::IncompleteCoverage;
        }
        for (auto const& requirement : requirements) {
            ConversionReport const* matching = nullptr;
            for (auto const& report : reports) {
                if (report.key == requirement.key) {
                    matching = &report;
                    break;
                }
            }
            if (matching == nullptr) {
                return BootstrapDecision::IncompleteCoverage;
            }
            if (!matching->permitsBootstrap()) {
                return BootstrapDecision::UnsafeConversion;
            }
        }
        return BootstrapDecision::Ready;
    }

    [[nodiscard]] constexpr bool ready() const noexcept {
        return evaluate() == BootstrapDecision::Ready;
    }

private:
    [[nodiscard]] constexpr bool isValidTarget() const noexcept {
        switch (target.release) {
        case TargetRelease::Minecraft1_26_30:
            return target.gameVersion == "1.26.30" && target.canonicalProtocol == kCanonicalProtocol
                && target.protocol.has_value() && target.protocol.value() == kP1001Protocol;
        case TargetRelease::Minecraft1_26_40:
            return target.gameVersion == "1.26.40" && target.canonicalProtocol == kCanonicalProtocol
                && !target.protocol.has_value();
        }
        return false;
    }

    [[nodiscard]] constexpr BootstrapDecision evaluateGates() const noexcept {
        if (gates.size() != kRequiredBootstrapGates.size()) {
            return BootstrapDecision::MissingEvidence;
        }
        for (std::size_t index = 0; index < gates.size(); ++index) {
            auto const& gate = gates[index];
            if (!isValidGateKind(gate.kind) || !isValidEvidenceState(gate.state)) {
                return BootstrapDecision::InvalidEvidence;
            }
            for (std::size_t previous = 0; previous < index; ++previous) {
                if (gates[previous].kind == gate.kind) {
                    return BootstrapDecision::InvalidEvidence;
                }
            }
            bool required = false;
            for (auto requiredKind : kRequiredBootstrapGates) {
                if (requiredKind == gate.kind) {
                    required = true;
                    break;
                }
            }
            if (!required) {
                return BootstrapDecision::InvalidEvidence;
            }
            if (gate.state != EvidenceState::Verified) {
                return BootstrapDecision::MissingEvidence;
            }
        }
        return BootstrapDecision::Ready;
    }
};

} // namespace magicstar::packet_adapters
