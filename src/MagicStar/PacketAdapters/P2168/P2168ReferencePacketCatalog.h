#pragma once

#include "MagicStar/PacketAdapters/Common/ReferencePacketCatalog.h"

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

namespace magicstar::packet_adapters {

// Keep these identities separate from AdapterKey and the p1001 coverage contract.
// A selected upstream ID does not establish a schema, native ABI or runtime support.
struct P2168ReferencePacketEntry {
    PacketDirection direction;
    PacketId wirePacketId;
    std::string_view upstreamPacketSymbol;
    std::string_view packetSourcePath;
    ReferenceCatalogStatus status;

    constexpr bool operator==(P2168ReferencePacketEntry const&) const = default;
};

inline constexpr ReferencePacketCatalogSource kP2168ReferencePacketCatalogSource{
    1,
    "magicstar/p2168-selected-initial-reference/v1",
    "https://github.com/Sandertv/gophertunnel",
    ReferenceCatalogRevisionKind::GitCommit,
    "b36ddade9b46092f7520c4bc5d0cf0ae00c69e31",
    "minecraft/protocol/info.go",
    "minecraft/protocol/packet/id.go",
    "MIT",
    2168,
    "1.26.40",
};

inline constexpr std::array<P2168ReferencePacketEntry, 13> kP2168SelectedReferencePacketEntries{{
    {PacketDirection::ClientToServer, 1, "IDLogin", "minecraft/protocol/packet/login.go", ReferenceCatalogStatus::ReferenceOnly},
    {PacketDirection::ClientToServer, 8, "IDResourcePackClientResponse", "minecraft/protocol/packet/resource_pack_client_response.go", ReferenceCatalogStatus::ReferenceOnly},
    {PacketDirection::ClientToServer, 84, "IDResourcePackChunkRequest", "minecraft/protocol/packet/resource_pack_chunk_request.go", ReferenceCatalogStatus::ReferenceOnly},
    {PacketDirection::ClientToServer, 193, "IDRequestNetworkSettings", "minecraft/protocol/packet/request_network_settings.go", ReferenceCatalogStatus::ReferenceOnly},
    {PacketDirection::ServerToClient, 2, "IDPlayStatus", "minecraft/protocol/packet/play_status.go", ReferenceCatalogStatus::ReferenceOnly},
    {PacketDirection::ServerToClient, 6, "IDResourcePacksInfo", "minecraft/protocol/packet/resource_packs_info.go", ReferenceCatalogStatus::ReferenceOnly},
    {PacketDirection::ServerToClient, 7, "IDResourcePackStack", "minecraft/protocol/packet/resource_pack_stack.go", ReferenceCatalogStatus::ReferenceOnly},
    {PacketDirection::ServerToClient, 11, "IDStartGame", "minecraft/protocol/packet/start_game.go", ReferenceCatalogStatus::ReferenceOnly},
    {PacketDirection::ServerToClient, 82, "IDResourcePackDataInfo", "minecraft/protocol/packet/resource_pack_data_info.go", ReferenceCatalogStatus::ReferenceOnly},
    {PacketDirection::ServerToClient, 83, "IDResourcePackChunkData", "minecraft/protocol/packet/resource_pack_chunk_data.go", ReferenceCatalogStatus::ReferenceOnly},
    {PacketDirection::ServerToClient, 122, "IDBiomeDefinitionList", "minecraft/protocol/packet/biome_definition_list.go", ReferenceCatalogStatus::ReferenceOnly},
    {PacketDirection::ServerToClient, 143, "IDNetworkSettings", "minecraft/protocol/packet/network_settings.go", ReferenceCatalogStatus::ReferenceOnly},
    {PacketDirection::ServerToClient, 162, "IDItemRegistry", "minecraft/protocol/packet/item_registry.go", ReferenceCatalogStatus::ReferenceOnly},
}};

namespace detail {
[[nodiscard]] constexpr bool validP2168ReferenceMetadata() noexcept {
    for (std::size_t index = 0; index < kP2168SelectedReferencePacketEntries.size(); ++index) {
        auto const& entry = kP2168SelectedReferencePacketEntries[index];
        if (!AdapterRegistry::isValidDirection(entry.direction) || entry.wirePacketId == 0
            || entry.wirePacketId > 0x3ff || entry.upstreamPacketSymbol.empty()
            || !entry.packetSourcePath.starts_with("minecraft/protocol/packet/")
            || !entry.packetSourcePath.ends_with(".go")
            || entry.status != ReferenceCatalogStatus::ReferenceOnly) {
            return false;
        }
        for (std::size_t previous = 0; previous < index; ++previous) {
            auto const& prior = kP2168SelectedReferencePacketEntries[previous];
            if (prior.direction == entry.direction && prior.wirePacketId == entry.wirePacketId) {
                return false;
            }
        }
    }
    return true;
}
} // namespace detail

[[nodiscard]] constexpr std::optional<P2168ReferencePacketEntry> findP2168ReferencePacket(
    PacketDirection direction,
    PacketId wirePacketId
) noexcept {
    for (auto const& entry : kP2168SelectedReferencePacketEntries) {
        if (entry.direction == direction && entry.wirePacketId == wirePacketId) {
            return entry;
        }
    }
    return std::nullopt;
}

static_assert(detail::validP2168ReferenceMetadata());

} // namespace magicstar::packet_adapters
