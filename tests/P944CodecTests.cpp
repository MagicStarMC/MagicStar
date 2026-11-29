#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P944/P944AvailableCommands.h"
#include "MagicStar/PacketAdapters/P944/P944ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P944/P944Gameplay.h"
#include "MagicStar/PacketAdapters/P944/P944Input.h"
#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/PacketAdapters/P944/P944InitialWorld.h"
#include "MagicStar/ProtocolRegistry.h"
#include "MagicStar/Runtime/IngressConnections.h"
#include "fixtures/ChestMinecartAddActor.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {
void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

std::string bytes(std::initializer_list<unsigned> values) {
    std::string result;
    for (unsigned value : values) result.push_back(static_cast<char>(value));
    return result;
}
}

void runP944CodecTests() {
    using namespace packet_adapters;
    require(ProtocolRegistry{}.isEnabled(944) == (backend::kProtocol == 944), "944 escaped the canary gate");
    require(!OwnsLatestIngress(944, LatestLoginState::None) && OwnsLatestIngress(944, LatestLoginState::Forwarded),
            "944 route took ownership before admission");
    require(detail::kP944ActorNames.size() == 135 && IsP944VanillaActor("minecraft:zombie") &&
            IsP944VanillaActor("minecraft:xp_orb") && IsP944VanillaActor("minecraft:chest_minecart") &&
            !IsP944VanillaActor("minecraft:sulfur_cube"), "944 vanilla actor directory mismatch");
    detail::StartGameCursor directory(std::string_view(detail::kP944ActorDirectory, sizeof(detail::kP944ActorDirectory) - 1));
    require(detail::ReadNetworkNbtCompound(directory) && directory.finished(), "944 actor directory is invalid NBT");

    std::size_t strictHoles = 0;
    for (const auto& row : detail::kP944BlockProjectionRows) {
        require(ProjectP2225TerrainToP944(row.source).has_value(), "944 source state has no terrain display");
        if (!ProjectP2225BlockToP944(row.source)) ++strictHoles;
    }
    require(strictHoles == 3339 && !ProjectP2225TerrainToP944(0), "944 display fallback leaked into strict projection");

    std::string output = "sentinel";
    const auto actor = fixtures::kChestMinecartAddActor;
    require(ConvertP2225ActorToP944(13, actor, output, nullptr) == P2225ActorDataConversionStatus::Converted,
            "944 dropped a vanilla minecart with newer metadata");
    require(output.size() < actor.size(), "944 retained the source-only spawn tail");
    output = "sentinel";
    require(ConvertP2225ActorToP944(13, actor.substr(0, actor.size() - 1), output, nullptr) ==
            P2225ActorDataConversionStatus::Malformed && output == "sentinel", "944 accepted a truncated entity");
    require(ProjectP2225ActorEventToP944(bytes({1, 2, 4, 0}), output) && output == bytes({1, 2, 4}),
            "944 actor event still has the newer optional position flag");
    std::uint32_t symbol = 0;
    require(detail::ProjectP944CommandSymbol(0x100059, symbol) && symbol == 0x100056 &&
            !detail::ProjectP944CommandSymbol(0x100056, symbol) && !detail::ProjectP944CommandSymbol(0x100004, symbol),
            "944 command parameter mapping disagrees with the effective target serializer");

    const auto cacheFreeSlot = bytes({120, 0, 0, 0}) + std::string(8, '\0');
    require(ConvertP2225InventorySlotToP944(cacheFreeSlot, output, nullptr) == P944InventoryStatus::Converted &&
            output == bytes({120, 0, 0, 0, 0, 0}), "944 offhand slot needs the observed empty container");
    output = "sentinel";
    require(ConvertP2225InventorySlotToP944(bytes({3, 0, 0, 0}) + std::string(8, '\0'), output, nullptr) ==
            P944InventoryStatus::Unsupported && output == "sentinel", "944 guessed an absent container");
    require(ConvertP944TransactionBodyToP2225(bytes({0, 0, 0}), output, {}) == P944InventoryStatus::Converted &&
            output == bytes({0, 0, 0, 0}), "944 normal transaction header differs from native");
    require(ConvertP944SubChunkRequestToP2225(bytes({175, 1, 0, 2, 4, 6, 1, 0, 0, 0, 0, 1, 0}), output) ==
            P2225ChunkConversionStatus::Converted &&
            output == bytes({175, 1, 0, 1, 0, 1, 0, 1, 0, 0, 0, 2, 0, 0, 0, 3, 0, 0, 0}),
            "944 signed-center SubChunk request was not rewritten");
}
} // namespace magicstar::tests
