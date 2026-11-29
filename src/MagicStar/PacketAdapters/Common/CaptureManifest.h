#pragma once

#include "MagicStar/PacketAdapters/Common/BootstrapContracts.h"
#include "MagicStar/PacketAdapters/Common/FixtureEnvelope.h"

#include <cstddef>
#include <span>

namespace magicstar::packet_adapters {

inline constexpr std::size_t kNoCaptureManifestEntryIndex = static_cast<std::size_t>(-1);

struct CaptureManifestEntry {
    // The row binds a canonical conversion requirement to the captured client-wire fixture.
    AdapterKey requirementKey{};
    std::size_t fixtureIndex{};
};

enum class CaptureManifestStatus : std::uint8_t {
    ValidForReview,
    InvalidTarget,
    InvalidEntry,
    InvalidFixture,
    InconsistentProvenance,
    DuplicateRequirement,
    DuplicateFixture,
    DuplicateWirePacket,
    UnexpectedRequirement,
    IncompleteCoverage,
    FixtureCountMismatch,
    MissingWirePayload,
};

struct CaptureManifestResult {
    CaptureManifestStatus status{CaptureManifestStatus::InvalidTarget};
    std::size_t entryIndex{kNoCaptureManifestEntryIndex};
    FixtureValidation fixtureValidation{FixtureValidation::Valid};
    std::size_t coveredRequirementCount{};
    std::size_t wirePayloadCount{};

    [[nodiscard]] constexpr bool structurallyValid() const noexcept {
        return status == CaptureManifestStatus::ValidForReview
            || status == CaptureManifestStatus::MissingWirePayload;
    }

    [[nodiscard]] constexpr bool validForReview() const noexcept {
        return status == CaptureManifestStatus::ValidForReview;
    }
};

struct P1001CaptureManifest {
    BootstrapTarget target{};
    std::span<CaptureManifestEntry const> entries{};
    std::span<FixtureEnvelope const> fixtures{};

    [[nodiscard]] CaptureManifestResult validate() const noexcept {
        CaptureManifestResult result{};

        if (target != kP1001Target) {
            result.status = CaptureManifestStatus::InvalidTarget;
            return result;
        }

        for (std::size_t index = 0; index < entries.size(); ++index) {
            auto const& entry = entries[index];
            if (!AdapterRegistry::isValidKey(entry.requirementKey)
                || !isP1001Key(entry.requirementKey)) {
                result.status = CaptureManifestStatus::InvalidEntry;
                result.entryIndex = index;
                return result;
            }

            bool canonical = false;
            for (auto const& requirement : kP1001BootstrapRequirements) {
                if (entry.requirementKey == requirement.key) {
                    canonical = true;
                    break;
                }
            }
            if (!canonical) {
                result.status = CaptureManifestStatus::UnexpectedRequirement;
                result.entryIndex = index;
                return result;
            }

            for (std::size_t previous = 0; previous < index; ++previous) {
                if (entries[previous].requirementKey == entry.requirementKey) {
                    result.status = CaptureManifestStatus::DuplicateRequirement;
                    result.entryIndex = index;
                    return result;
                }
            }
            ++result.coveredRequirementCount;
        }

        if (result.coveredRequirementCount != kP1001BootstrapRequirements.size()) {
            result.status = CaptureManifestStatus::IncompleteCoverage;
            return result;
        }
        if (fixtures.size() != entries.size()) {
            result.status = CaptureManifestStatus::FixtureCountMismatch;
            return result;
        }

        for (std::size_t index = 0; index < entries.size(); ++index) {
            auto const fixtureIndex = entries[index].fixtureIndex;
            if (fixtureIndex >= fixtures.size()) {
                result.status = CaptureManifestStatus::InvalidEntry;
                result.entryIndex = index;
                return result;
            }
            for (std::size_t previous = 0; previous < index; ++previous) {
                if (entries[previous].fixtureIndex == fixtureIndex) {
                    result.status = CaptureManifestStatus::DuplicateFixture;
                    result.entryIndex = index;
                    return result;
                }
            }
        }

        for (std::size_t index = 0; index < entries.size(); ++index) {
            auto const validation = fixtures[entries[index].fixtureIndex].validate();
            if (validation != FixtureValidation::Valid) {
                result.status = CaptureManifestStatus::InvalidFixture;
                result.entryIndex = index;
                result.fixtureValidation = validation;
                return result;
            }
        }

        for (std::size_t index = 0; index < entries.size(); ++index) {
            auto const& entry = entries[index];
            auto const& fixture = fixtures[entry.fixtureIndex];
            if (fixture.clientProtocol != kP1001Protocol
                || fixture.canonicalProtocol != kCanonicalProtocol
                || fixture.direction != entry.requirementKey.direction
                || fixture.protocols != entry.requirementKey.protocols
                || (fixture.direction == PacketDirection::ClientToServer
                    && fixture.packetId != entry.requirementKey.sourcePacketId)) {
                // S2C packet IDs belong to the client wire domain and may differ from the p975 key.
                result.status = CaptureManifestStatus::InvalidEntry;
                result.entryIndex = index;
                return result;
            }
        }

        for (std::size_t index = 0; index < entries.size(); ++index) {
            auto const& fixture = fixtures[entries[index].fixtureIndex];
            for (std::size_t previous = 0; previous < index; ++previous) {
                auto const& previousFixture = fixtures[entries[previous].fixtureIndex];
                if (previousFixture.direction == fixture.direction
                    && previousFixture.packetId == fixture.packetId) {
                    result.status = CaptureManifestStatus::DuplicateWirePacket;
                    result.entryIndex = index;
                    return result;
                }
            }
        }

        auto const& provenance = fixtures[entries.front().fixtureIndex];
        for (std::size_t index = 1; index < entries.size(); ++index) {
            auto const& fixture = fixtures[entries[index].fixtureIndex];
            if (fixture.sourceId != provenance.sourceId
                || fixture.sourceBuild != provenance.sourceBuild) {
                result.status = CaptureManifestStatus::InconsistentProvenance;
                result.entryIndex = index;
                return result;
            }
        }

        std::size_t firstMissingWire = kNoCaptureManifestEntryIndex;
        for (std::size_t index = 0; index < entries.size(); ++index) {
            if (fixtures[entries[index].fixtureIndex].hasWirePayloadEvidence()) {
                ++result.wirePayloadCount;
            } else if (firstMissingWire == kNoCaptureManifestEntryIndex) {
                firstMissingWire = index;
            }
        }
        if (firstMissingWire != kNoCaptureManifestEntryIndex) {
            result.status = CaptureManifestStatus::MissingWirePayload;
            result.entryIndex = firstMissingWire;
            return result;
        }

        result.status = CaptureManifestStatus::ValidForReview;
        return result;
    }
};

} // namespace magicstar::packet_adapters
