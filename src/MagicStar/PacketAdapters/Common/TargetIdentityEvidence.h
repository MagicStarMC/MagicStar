#pragma once

#include "MagicStar/PacketAdapters/Common/AdapterContract.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>

namespace magicstar::packet_adapters {

enum class TargetIdentityEvidenceScope : std::uint8_t {
    RequestNetworkSettingsOnlyNoLogin,
};

enum class TargetIdentityEvidenceStatus : std::uint8_t {
    Missing,
    OfficialAssetAndNoLoginIdentityVerified,
};

struct TargetIdentityEvidence {
    std::string_view exactGameVersion;
    ProtocolId protocol;
    std::string_view archiveSha256;
    std::string_view executableSha256;
    std::uint64_t buildId;
    std::string_view signerSubject;
    std::string_view signerThumbprint;
    ProtocolId lowerRejectedProtocol;
    ProtocolId upperRejectedProtocol;
    std::uint32_t requestNetworkSettingsPacketsSent;
    std::uint32_t loginPacketsSent;
    TargetIdentityEvidenceScope scope;
    TargetIdentityEvidenceStatus status;

    constexpr bool operator==(TargetIdentityEvidence const&) const = default;
};

inline constexpr std::string_view kMicrosoftCorporationSignerSubject =
    "CN=Microsoft Corporation, O=Microsoft Corporation, L=Redmond, S=Washington, C=US";
inline constexpr std::size_t kTargetIdentityEvidenceCount = 2;

[[nodiscard]] constexpr bool validTargetIdentityEvidence(
    TargetIdentityEvidence const& evidence
) noexcept {
    auto const validExactVersion = [](std::string_view version) constexpr {
        std::size_t componentCount = 1;
        bool componentHasDigit = false;
        for (char character : version) {
            if (character == '.') {
                if (!componentHasDigit || componentCount == 4) {
                    return false;
                }
                ++componentCount;
                componentHasDigit = false;
            } else if (character >= '0' && character <= '9') {
                componentHasDigit = true;
            } else {
                return false;
            }
        }
        return componentCount == 4 && componentHasDigit;
    };
    auto const validLowerHex = [](std::string_view value, std::size_t length) constexpr {
        if (value.size() != length) {
            return false;
        }
        for (char character : value) {
            if (!((character >= '0' && character <= '9')
                  || (character >= 'a' && character <= 'f'))) {
                return false;
            }
        }
        return true;
    };
    auto const validUpperHex = [](std::string_view value, std::size_t length) constexpr {
        if (value.size() != length) {
            return false;
        }
        for (char character : value) {
            if (!((character >= '0' && character <= '9')
                  || (character >= 'A' && character <= 'F'))) {
                return false;
            }
        }
        return true;
    };

    if (!validExactVersion(evidence.exactGameVersion) || evidence.protocol <= 0
        || evidence.buildId == 0 || !validLowerHex(evidence.archiveSha256, 64)
        || !validLowerHex(evidence.executableSha256, 64)
        || evidence.signerSubject != kMicrosoftCorporationSignerSubject
        || !validUpperHex(evidence.signerThumbprint, 40)) {
        return false;
    }
    if (evidence.protocol == std::numeric_limits<ProtocolId>::max()
        || evidence.protocol == std::numeric_limits<ProtocolId>::min()
        || evidence.lowerRejectedProtocol != evidence.protocol - 1
        || evidence.upperRejectedProtocol != evidence.protocol + 1) {
        return false;
    }
    if (evidence.requestNetworkSettingsPacketsSent != 1 || evidence.loginPacketsSent != 0
        || evidence.scope != TargetIdentityEvidenceScope::RequestNetworkSettingsOnlyNoLogin
        || evidence.status
            != TargetIdentityEvidenceStatus::OfficialAssetAndNoLoginIdentityVerified) {
        return false;
    }
    return true;
}

[[nodiscard]] constexpr bool validTargetIdentityEvidenceTable(
    std::span<TargetIdentityEvidence const> evidenceTable
) noexcept {
    if (evidenceTable.size() != kTargetIdentityEvidenceCount) {
        return false;
    }
    for (std::size_t index = 0; index < evidenceTable.size(); ++index) {
        auto const& evidence = evidenceTable[index];
        if (!validTargetIdentityEvidence(evidence)) {
            return false;
        }
        for (std::size_t previous = 0; previous < index; ++previous) {
            auto const& prior = evidenceTable[previous];
            if (prior.exactGameVersion == evidence.exactGameVersion
                || prior.protocol == evidence.protocol || prior.buildId == evidence.buildId
                || prior.archiveSha256 == evidence.archiveSha256
                || prior.executableSha256 == evidence.executableSha256) {
                return false;
            }
        }
    }
    return true;
}

inline constexpr std::array<TargetIdentityEvidence, kTargetIdentityEvidenceCount>
    kTargetIdentityEvidenceTable{{
    {
        "1.26.30.5",
        1001,
        "ba45398e0a611d570732ffbddbc4d195d0902fd4437cbb9e371dfccb4b290e37",
        "faab0dd816aa146896c22d15b90effb51d2b27724ab675cd48151c45b42ee7fc",
        46323734,
        kMicrosoftCorporationSignerSubject,
        "AB172913A2960A224809EE8A0C371CD47A079B72",
        1000,
        1002,
        1,
        0,
        TargetIdentityEvidenceScope::RequestNetworkSettingsOnlyNoLogin,
        TargetIdentityEvidenceStatus::OfficialAssetAndNoLoginIdentityVerified,
    },
    {
        "1.26.40.8",
        2168,
        "7b649671e1d88f8bd1499c580910f099e27533efc213f9faf5a5c68dd41a77c9",
        "e7775e636b9fdcbc354823d92d0c22c12738a2141d12557d856744293d258372",
        48609425,
        kMicrosoftCorporationSignerSubject,
        "1D77A9B9E8FE2075D9AD15123257FB90DB0DA4A1",
        2167,
        2169,
        1,
        0,
        TargetIdentityEvidenceScope::RequestNetworkSettingsOnlyNoLogin,
        TargetIdentityEvidenceStatus::OfficialAssetAndNoLoginIdentityVerified,
    },
}};

static_assert(kTargetIdentityEvidenceTable.size() == kTargetIdentityEvidenceCount);
static_assert(validTargetIdentityEvidenceTable(kTargetIdentityEvidenceTable));

[[nodiscard]] constexpr std::optional<TargetIdentityEvidence> findTargetIdentityEvidenceByVersion(
    std::string_view exactGameVersion
) noexcept {
    for (auto const& evidence : kTargetIdentityEvidenceTable) {
        if (evidence.exactGameVersion == exactGameVersion) {
            return evidence;
        }
    }
    return std::nullopt;
}

[[nodiscard]] constexpr std::optional<TargetIdentityEvidence> findTargetIdentityEvidenceByProtocol(
    ProtocolId protocol
) noexcept {
    for (auto const& evidence : kTargetIdentityEvidenceTable) {
        if (evidence.protocol == protocol) {
            return evidence;
        }
    }
    return std::nullopt;
}

} // namespace magicstar::packet_adapters
