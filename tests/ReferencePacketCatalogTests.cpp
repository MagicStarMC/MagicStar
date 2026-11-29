#include "MagicStar/PacketAdapters/Common/ReferencePacketCatalog.h"
#include "MagicStar/PacketAdapters/Common/TargetIdentityEvidence.h"
#include "MagicStar/ProtocolRegistry.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>

namespace magicstar::tests {

namespace {

using namespace packet_adapters;

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string{message});
    }
}

constexpr std::array<std::string_view, 13> kExpectedSymbols{{
    "IDLogin",
    "IDResourcePackClientResponse",
    "IDResourcePackChunkRequest",
    "IDRequestNetworkSettings",
    "IDPlayStatus",
    "IDResourcePacksInfo",
    "IDResourcePackStack",
    "IDStartGame",
    "IDResourcePackDataInfo",
    "IDResourcePackChunkData",
    "IDBiomeDefinitionList",
    "IDNetworkSettings",
    "IDItemRegistry",
}};

constexpr std::array<PacketId, 13> kExpectedWirePacketIds{{
    1, 8, 84, 193, 2, 6, 7, 11, 82, 83, 122, 143, 162,
}};

constexpr std::array<AdapterKey, 13> kExpectedRequirementKeys{{
    {PacketDirection::ClientToServer, {1001, 975}, 1},
    {PacketDirection::ClientToServer, {1001, 975}, 8},
    {PacketDirection::ClientToServer, {1001, 975}, 84},
    {PacketDirection::ClientToServer, {1001, 975}, 193},
    {PacketDirection::ServerToClient, {975, 1001}, 2},
    {PacketDirection::ServerToClient, {975, 1001}, 6},
    {PacketDirection::ServerToClient, {975, 1001}, 7},
    {PacketDirection::ServerToClient, {975, 1001}, 11},
    {PacketDirection::ServerToClient, {975, 1001}, 82},
    {PacketDirection::ServerToClient, {975, 1001}, 83},
    {PacketDirection::ServerToClient, {975, 1001}, 122},
    {PacketDirection::ServerToClient, {975, 1001}, 143},
    {PacketDirection::ServerToClient, {975, 1001}, 162},
}};

static_assert(!std::is_same_v<ReferenceCatalogStatus, EvidenceState>);
static_assert(kP1001ReferencePacketCatalog.valid());
static_assert(kP1001ReferencePacketCatalog.findByRequirement(
    kP1001BootstrapRequirements[0].key
).has_value());
static_assert(kP1001ReferencePacketCatalog.findByWirePacket(
    PacketDirection::ServerToClient,
    162
).has_value());

ReferencePacketCatalog catalogWith(
    ReferencePacketCatalogSource const& source,
    std::array<ReferencePacketCatalogEntry, 13> const& entries
) {
    return {source, entries};
}

void testMetadataKnownAnswer() {
    auto const& source = kP1001ReferencePacketCatalog.source();
    require(source.catalogFormat == 1, "catalog format mismatch");
    require(source.catalogId == "magicstar/p1001-bootstrap-reference/v1", "catalog ID mismatch");
    require(source.repository == "https://github.com/Sandertv/gophertunnel", "repository mismatch");
    require(source.revisionKind == ReferenceCatalogRevisionKind::GitCommit, "revision kind mismatch");
    require(source.revision == "6353c49baf32edb06fb6af7a3c9c29baff9e2f6f", "revision mismatch");
    require(source.protocolInfoPath == "minecraft/protocol/info.go", "protocol info path mismatch");
    require(source.packetIdPath == "minecraft/protocol/packet/id.go", "packet ID path mismatch");
    require(source.licenseSpdx == "MIT", "license SPDX mismatch");
    require(source.upstreamProtocol == 1001, "upstream protocol mismatch");
    require(source.upstreamVersion == "1.26.30", "upstream version mismatch");
}

void testExactMappingAndCoverage() {
    auto const entries = kP1001ReferencePacketCatalog.entries();
    require(entries.size() == 13, "catalog row count mismatch");

    std::size_t clientToServer = 0;
    std::size_t serverToClient = 0;
    for (std::size_t index = 0; index < entries.size(); ++index) {
        auto const& entry = entries[index];
        require(entry.requirementKey == kExpectedRequirementKeys[index], "requirement key KAT mismatch");
        require(entry.requirementKey == kP1001BootstrapRequirements[index].key, "canonical coverage mismatch");
        require(entry.clientWirePacketId == kExpectedWirePacketIds[index], "wire packet ID mismatch");
        require(entry.upstreamPacketSymbol == kExpectedSymbols[index], "packet symbol mismatch");
        require(entry.status == ReferenceCatalogStatus::ReferenceOnly, "catalog status mismatch");
        if (entry.requirementKey.direction == PacketDirection::ClientToServer) {
            ++clientToServer;
        } else {
            ++serverToClient;
        }
    }
    require(clientToServer == 4, "C2S row count mismatch");
    require(serverToClient == 9, "S2C row count mismatch");

    auto reordered = kP1001ReferencePacketCatalogEntries;
    std::reverse(reordered.begin(), reordered.end());
    require(catalogWith(kP1001ReferencePacketCatalogSource, reordered).valid(), "reordered catalog rejected");

    auto sourceEntries = kP1001ReferencePacketCatalogEntries;
    auto ownedCatalog = catalogWith(kP1001ReferencePacketCatalogSource, sourceEntries);
    sourceEntries[0].clientWirePacketId = 999;
    require(ownedCatalog.valid(), "catalog did not retain its owned entry copy");
    require(ownedCatalog.entries()[0].clientWirePacketId == 1, "catalog entries alias caller storage");
}

void testTableShapeAndUniqueness() {
    require(!validReferencePacketCatalogEntries({}), "empty catalog accepted");

    auto entries = kP1001ReferencePacketCatalogEntries;
    require(!validReferencePacketCatalogEntries(
        std::span<ReferencePacketCatalogEntry const>{entries}.first(12)
    ), "12-row catalog accepted");

    std::array<ReferencePacketCatalogEntry, 14> extra{};
    std::copy(entries.begin(), entries.end(), extra.begin());
    extra[13] = entries[0];
    require(!validReferencePacketCatalogEntries(extra), "14-row catalog accepted");

    entries = kP1001ReferencePacketCatalogEntries;
    entries[1].requirementKey = entries[0].requirementKey;
    require(!catalogWith(kP1001ReferencePacketCatalogSource, entries).valid(), "duplicate requirement accepted");

    entries = kP1001ReferencePacketCatalogEntries;
    entries[1].clientWirePacketId = entries[0].clientWirePacketId;
    require(!catalogWith(kP1001ReferencePacketCatalogSource, entries).valid(), "duplicate wire key accepted");

    entries = kP1001ReferencePacketCatalogEntries;
    entries[1].upstreamPacketSymbol = entries[0].upstreamPacketSymbol;
    require(!catalogWith(kP1001ReferencePacketCatalogSource, entries).valid(), "duplicate symbol accepted");
}

void testMetadataValidation() {
    auto source = kP1001ReferencePacketCatalogSource;
    auto const rejected = [&](std::string_view message) {
        require(!catalogWith(source, kP1001ReferencePacketCatalogEntries).valid(), message);
    };

    source.catalogFormat = 2;
    rejected("wrong catalog format accepted");
    source = kP1001ReferencePacketCatalogSource;
    source.catalogId = "magicstar/p1001-bootstrap-reference/v2";
    rejected("wrong catalog ID accepted");
    source = kP1001ReferencePacketCatalogSource;
    source.repository = "https://example.invalid/gophertunnel";
    rejected("wrong repository accepted");
    source = kP1001ReferencePacketCatalogSource;
    source.revisionKind = static_cast<ReferenceCatalogRevisionKind>(9);
    rejected("invalid revision kind accepted");
    source = kP1001ReferencePacketCatalogSource;
    source.protocolInfoPath = "protocol/info.go";
    rejected("wrong protocol info path accepted");
    source = kP1001ReferencePacketCatalogSource;
    source.packetIdPath = "protocol/packet/id.go";
    rejected("wrong packet ID path accepted");
    source = kP1001ReferencePacketCatalogSource;
    source.licenseSpdx = "Apache-2.0";
    rejected("wrong license accepted");
    source = kP1001ReferencePacketCatalogSource;
    source.upstreamProtocol = 2168;
    rejected("wrong upstream protocol accepted");
    source = kP1001ReferencePacketCatalogSource;
    source.upstreamVersion = "1.26.30.5";
    rejected("official patch claim accepted");

    for (auto revision : {
        std::string_view{""},
        std::string_view{"85f39490288ab0b7cc9de4f447a9013dd0ec16e0"},
        std::string_view{"6353c49baf32edb06fb6af7a3c9c29baff9e2f"},
        std::string_view{"6353c49baf32edb06fb6af7a3c9c29baff9e2f6ff"},
        std::string_view{"6353C49BAF32EDB06FB6AF7A3C9C29BAFF9E2F6F"},
        std::string_view{"6353c49baf32edb06fb6af7a3c9c29baff9e2f6g"},
    }) {
        source = kP1001ReferencePacketCatalogSource;
        source.revision = revision;
        rejected("invalid or wrong revision accepted");
    }
}

void testMalformedEntries() {
    auto entries = kP1001ReferencePacketCatalogEntries;
    entries[0].requirementKey.direction = static_cast<PacketDirection>(9);
    require(!catalogWith(kP1001ReferencePacketCatalogSource, entries).valid(), "invalid direction accepted");

    entries = kP1001ReferencePacketCatalogEntries;
    entries[0].requirementKey.protocols = {2168, kCanonicalProtocol};
    require(!catalogWith(kP1001ReferencePacketCatalogSource, entries).valid(), "p2168 pair accepted");

    entries = kP1001ReferencePacketCatalogEntries;
    entries[0].requirementKey.protocols = {kCanonicalProtocol, kP1001Protocol};
    require(!catalogWith(kP1001ReferencePacketCatalogSource, entries).valid(), "reversed protocol pair accepted");

    entries = kP1001ReferencePacketCatalogEntries;
    entries[0].requirementKey.sourcePacketId = 0;
    require(!catalogWith(kP1001ReferencePacketCatalogSource, entries).valid(), "zero requirement ID accepted");

    entries = kP1001ReferencePacketCatalogEntries;
    entries[0].clientWirePacketId = 0;
    require(!catalogWith(kP1001ReferencePacketCatalogSource, entries).valid(), "zero wire ID accepted");

    entries = kP1001ReferencePacketCatalogEntries;
    ++entries[0].clientWirePacketId;
    require(!catalogWith(kP1001ReferencePacketCatalogSource, entries).valid(), "wrong C2S wire ID accepted");

    entries = kP1001ReferencePacketCatalogEntries;
    ++entries[4].clientWirePacketId;
    require(!catalogWith(kP1001ReferencePacketCatalogSource, entries).valid(), "wrong S2C wire ID accepted");

    entries = kP1001ReferencePacketCatalogEntries;
    entries[4].upstreamPacketSymbol = "IDLogin";
    require(!catalogWith(kP1001ReferencePacketCatalogSource, entries).valid(), "wrong symbol accepted");

    entries = kP1001ReferencePacketCatalogEntries;
    entries[0].status = static_cast<ReferenceCatalogStatus>(9);
    require(!catalogWith(kP1001ReferencePacketCatalogSource, entries).valid(), "invalid local status accepted");
}

void testLookupsFailClosed() {
    for (auto const& entry : kP1001ReferencePacketCatalogEntries) {
        auto byRequirement = kP1001ReferencePacketCatalog.findByRequirement(entry.requirementKey);
        require(byRequirement.has_value() && byRequirement.value() == entry, "requirement lookup mismatch");
        auto byWire = kP1001ReferencePacketCatalog.findByWirePacket(
            entry.requirementKey.direction,
            entry.clientWirePacketId
        );
        require(byWire.has_value() && byWire.value() == entry, "wire lookup mismatch");
    }

    require(!kP1001ReferencePacketCatalog.findByRequirement(
        {PacketDirection::ClientToServer, {1001, 975}, 999}
    ).has_value(), "unknown requirement matched");
    require(!kP1001ReferencePacketCatalog.findByRequirement(
        {PacketDirection::ClientToServer, {975, 1001}, 1}
    ).has_value(), "reversed requirement matched");
    require(!kP1001ReferencePacketCatalog.findByRequirement(
        {PacketDirection::ClientToServer, {975, 975}, 1}
    ).has_value(), "p975 requirement matched");
    require(!kP1001ReferencePacketCatalog.findByRequirement(
        {PacketDirection::ClientToServer, {2168, 975}, 1}
    ).has_value(), "p2168 requirement matched");
    require(!kP1001ReferencePacketCatalog.findByWirePacket(
        PacketDirection::ServerToClient,
        1
    ).has_value(), "reverse-direction wire lookup matched");
    require(!kP1001ReferencePacketCatalog.findByWirePacket(
        PacketDirection::ClientToServer,
        999
    ).has_value(), "unknown wire lookup matched");

    auto invalid = kP1001ReferencePacketCatalogEntries;
    invalid[1].requirementKey = invalid[0].requirementKey;
    auto invalidCatalog = catalogWith(kP1001ReferencePacketCatalogSource, invalid);
    require(!invalidCatalog.findByRequirement(invalid[0].requirementKey).has_value(), "invalid catalog requirement lookup did not fail closed");
    require(!invalidCatalog.findByWirePacket(PacketDirection::ClientToServer, 1).has_value(), "invalid catalog wire lookup did not fail closed");
}

void testRuntimeAndEvidenceBoundaries() {
    ProtocolRegistry registry;
    require(!registry.isEnabled(1001), "p1001 registry entry was enabled");
    require(!registry.isEnabled(2168), "p2168 registry entry was enabled");
    require(kAdapterContracts.empty(), "reference catalog populated production adapters");
    require(kP1001Target.identityEvidence == EvidenceState::ReferenceOnly, "target evidence was promoted");
    for (auto const& requirement : kP1001BootstrapRequirements) {
        require(requirement.packetIdEvidence == EvidenceState::ReferenceOnly, "packet ID evidence was promoted");
        require(requirement.schemaEvidence == EvidenceState::ReferenceOnly, "schema evidence was promoted");
    }
    require(kTargetIdentityEvidenceTable.size() == 2, "S3C identity table size changed");
    require(validTargetIdentityEvidenceTable(kTargetIdentityEvidenceTable), "S3C identity table became invalid");
}

} // namespace

void runReferencePacketCatalogTests() {
    testMetadataKnownAnswer();
    testExactMappingAndCoverage();
    testTableShapeAndUniqueness();
    testMetadataValidation();
    testMalformedEntries();
    testLookupsFailClosed();
    testRuntimeAndEvidenceBoundaries();
}

} // namespace magicstar::tests
