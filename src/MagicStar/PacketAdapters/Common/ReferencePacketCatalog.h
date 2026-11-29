#pragma once

#include "MagicStar/PacketAdapters/Common/BootstrapContracts.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace magicstar::packet_adapters {

enum class ReferenceCatalogRevisionKind : std::uint8_t {
    GitCommit,
};

enum class ReferenceCatalogStatus : std::uint8_t {
    ReferenceOnly,
};

struct ReferencePacketCatalogSource {
    std::uint32_t catalogFormat;
    std::string_view catalogId;
    std::string_view repository;
    ReferenceCatalogRevisionKind revisionKind;
    std::string_view revision;
    std::string_view protocolInfoPath;
    std::string_view packetIdPath;
    std::string_view licenseSpdx;
    ProtocolId upstreamProtocol;
    std::string_view upstreamVersion;

    constexpr bool operator==(ReferencePacketCatalogSource const&) const = default;
};

struct ReferencePacketCatalogEntry {
    AdapterKey requirementKey;
    PacketId clientWirePacketId;
    std::string_view upstreamPacketSymbol;
    ReferenceCatalogStatus status;

    constexpr bool operator==(ReferencePacketCatalogEntry const&) const = default;
};

inline constexpr ReferencePacketCatalogSource kP1001ReferencePacketCatalogSource{
    1,
    "magicstar/p1001-bootstrap-reference/v1",
    "https://github.com/Sandertv/gophertunnel",
    ReferenceCatalogRevisionKind::GitCommit,
    "6353c49baf32edb06fb6af7a3c9c29baff9e2f6f",
    "minecraft/protocol/info.go",
    "minecraft/protocol/packet/id.go",
    "MIT",
    kP1001Protocol,
    "1.26.30",
};

inline constexpr std::array<ReferencePacketCatalogEntry, 13> kP1001ReferencePacketCatalogEntries{{
    {{PacketDirection::ClientToServer, {1001, 975}, 1}, 1, "IDLogin", ReferenceCatalogStatus::ReferenceOnly},
    {{PacketDirection::ClientToServer, {1001, 975}, 8}, 8, "IDResourcePackClientResponse", ReferenceCatalogStatus::ReferenceOnly},
    {{PacketDirection::ClientToServer, {1001, 975}, 84}, 84, "IDResourcePackChunkRequest", ReferenceCatalogStatus::ReferenceOnly},
    {{PacketDirection::ClientToServer, {1001, 975}, 193}, 193, "IDRequestNetworkSettings", ReferenceCatalogStatus::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 2}, 2, "IDPlayStatus", ReferenceCatalogStatus::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 6}, 6, "IDResourcePacksInfo", ReferenceCatalogStatus::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 7}, 7, "IDResourcePackStack", ReferenceCatalogStatus::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 11}, 11, "IDStartGame", ReferenceCatalogStatus::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 82}, 82, "IDResourcePackDataInfo", ReferenceCatalogStatus::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 83}, 83, "IDResourcePackChunkData", ReferenceCatalogStatus::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 122}, 122, "IDBiomeDefinitionList", ReferenceCatalogStatus::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 143}, 143, "IDNetworkSettings", ReferenceCatalogStatus::ReferenceOnly},
    {{PacketDirection::ServerToClient, {975, 1001}, 162}, 162, "IDItemRegistry", ReferenceCatalogStatus::ReferenceOnly},
}};

[[nodiscard]] constexpr bool validReferencePacketCatalogSource(
    ReferencePacketCatalogSource const& source
) noexcept {
    return source == kP1001ReferencePacketCatalogSource;
}

[[nodiscard]] constexpr std::optional<ReferencePacketCatalogEntry>
expectedP1001ReferencePacket(AdapterKey const& requirementKey) noexcept {
    for (auto const& expected : kP1001ReferencePacketCatalogEntries) {
        if (expected.requirementKey == requirementKey) {
            return expected;
        }
    }
    return std::nullopt;
}

[[nodiscard]] constexpr bool validReferencePacketCatalogEntries(
    std::span<ReferencePacketCatalogEntry const> entries
) noexcept {
    if (entries.size() != kP1001BootstrapRequirements.size()) {
        return false;
    }

    for (std::size_t index = 0; index < entries.size(); ++index) {
        auto const& entry = entries[index];
        if (!AdapterRegistry::isValidDirection(entry.requirementKey.direction)
            || !isP1001Key(entry.requirementKey) || entry.requirementKey.sourcePacketId == 0
            || entry.clientWirePacketId == 0
            || entry.status != ReferenceCatalogStatus::ReferenceOnly) {
            return false;
        }
        if (entry.requirementKey.direction == PacketDirection::ClientToServer
            && entry.clientWirePacketId != entry.requirementKey.sourcePacketId) {
            return false;
        }

        auto const expected = expectedP1001ReferencePacket(entry.requirementKey);
        if (!expected.has_value() || expected->clientWirePacketId != entry.clientWirePacketId
            || expected->upstreamPacketSymbol != entry.upstreamPacketSymbol) {
            return false;
        }

        for (std::size_t previous = 0; previous < index; ++previous) {
            auto const& prior = entries[previous];
            if (prior.requirementKey == entry.requirementKey
                || (prior.requirementKey.direction == entry.requirementKey.direction
                    && prior.clientWirePacketId == entry.clientWirePacketId)
                || prior.upstreamPacketSymbol == entry.upstreamPacketSymbol) {
                return false;
            }
        }
    }

    for (auto const& requirement : kP1001BootstrapRequirements) {
        bool found = false;
        for (auto const& entry : entries) {
            if (entry.requirementKey == requirement.key) {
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

class ReferencePacketCatalog {
public:
    constexpr ReferencePacketCatalog(
        ReferencePacketCatalogSource source,
        std::array<ReferencePacketCatalogEntry, kP1001BootstrapRequirements.size()> entries
    ) noexcept
    : source_(source), entries_(entries) {}

    [[nodiscard]] constexpr ReferencePacketCatalogSource const& source() const noexcept {
        return source_;
    }

    [[nodiscard]] constexpr std::span<ReferencePacketCatalogEntry const> entries() const noexcept {
        return std::span<ReferencePacketCatalogEntry const>{entries_};
    }

    [[nodiscard]] constexpr bool valid() const noexcept {
        return validReferencePacketCatalogSource(source_)
            && validReferencePacketCatalogEntries(entries_);
    }

    [[nodiscard]] constexpr std::optional<ReferencePacketCatalogEntry> findByRequirement(
        AdapterKey const& requirementKey
    ) const noexcept {
        if (!valid()) {
            return std::nullopt;
        }
        for (auto const& entry : entries_) {
            if (entry.requirementKey == requirementKey) {
                return entry;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] constexpr std::optional<ReferencePacketCatalogEntry> findByWirePacket(
        PacketDirection direction,
        PacketId clientWirePacketId
    ) const noexcept {
        if (!valid()) {
            return std::nullopt;
        }
        for (auto const& entry : entries_) {
            if (entry.requirementKey.direction == direction
                && entry.clientWirePacketId == clientWirePacketId) {
                return entry;
            }
        }
        return std::nullopt;
    }

private:
    ReferencePacketCatalogSource source_;
    std::array<ReferencePacketCatalogEntry, kP1001BootstrapRequirements.size()> entries_;
};

inline constexpr ReferencePacketCatalog kP1001ReferencePacketCatalog{
    kP1001ReferencePacketCatalogSource,
    kP1001ReferencePacketCatalogEntries,
};

static_assert(kP1001ReferencePacketCatalogEntries.size() == 13);
static_assert(kP1001ReferencePacketCatalog.valid());

} // namespace magicstar::packet_adapters
