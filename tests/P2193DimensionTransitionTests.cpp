#include "MagicStar/Runtime/P2193DimensionTransition.h"
#include "MagicStar/Runtime/P2193WorldPublication.h"

#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

namespace magicstar::tests {
namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

void checkDimensionActorSelection() {
    using namespace packet_adapters;
    using Disposition = P2193WorldSendDisposition;
    constexpr auto start = DescribeP2193WorldPacket(11);
    constexpr auto metadata = DescribeP2193WorldPacket(39);
    P2193WorldPublication world;
    P2193PreparedWorldPayload payload{.announcedRuntimeId = 42};
    require(world.commit(start, true, world.select(start, true), payload) == Disposition::Forward,
            "the world must accept actor metadata");
    world.minecarts().publish(8, 13, "minecraft:chest_minecart");
    const auto previous = world.select(metadata, true, 13);
    const auto cancelled = world.dimension().stage({60});
    world.minecarts().publish(8, 13, "minecraft:hopper_minecart");
    const auto pending = world.select(metadata, true, 13);
    require(pending.minecart && pending.minecart->display.actor_type == "minecraft:hopper_minecart" &&
            world.commit(metadata, true, previous, payload) == Disposition::Skip,
            "the pending writer must resolve the destination actor");
    world.dimension().discard(cancelled);
    require(world.commit(metadata, true, pending, payload) == Disposition::Skip &&
            world.commit(metadata, true, previous, payload) == Disposition::Forward,
            "aborting must invalidate only the prepared destination metadata");
    const auto sent = world.dimension().stage({60});
    world.minecarts().publish(8, 13, "minecraft:hopper_minecart");
    const auto current = world.select(metadata, true, 13);
    require(world.dimension().publish(sent) &&
            world.commit(metadata, true, pending, payload) == Disposition::Skip &&
            world.commit(metadata, true, previous, payload) == Disposition::Skip &&
            world.commit(metadata, true, current, payload) == Disposition::Forward,
            "after retry, only the successful destination can commit its prepared actor metadata");
}

} // namespace

void runP2193DimensionTransitionTests() {
    checkDimensionActorSelection();
    P2193DimensionTransition first;
    P2193DimensionTransition replacement;
    require(first.acceptLoadingScreen(1, std::nullopt), "idless bootstrap start should continue");
    require(first.acceptLoadingScreen(2, std::nullopt), "idless bootstrap end should continue");
    require(!first.acceptLoadingScreen(1, 37), "client cannot create a loading screen");

    std::string frame(19, '\0');
    frame[0] = '\x02'; // Nether
    frame[14] = '\x01'; // Loading screen present
    frame[15] = '\x25'; // Little-endian 37
    const auto change = ReadP2193DimensionChange(frame);
    require(change && change->loadingScreenId == 37, "dimension change must decode the expected ID");
    const auto initial = first.stage(*change);
    require(!first.acceptLoadingScreen(1, 37), "preparation must not authorize a reply");
    require(!replacement.publish(initial), "a different peer cannot finish a pending send");
    replacement.discard(initial);
    require(first.publish(initial) && !first.publish(initial), "the native return publishes exactly once");
    require(!first.acceptLoadingScreen(1, std::nullopt), "idless reply cannot acknowledge an active ID");
    require(!first.acceptLoadingScreen(2, 38), "reply to a different ID must not consume the active ID");
    require(!replacement.acceptLoadingScreen(1, 37), "replacement connection cannot use the old ID");
    first.minecarts().publish(6, 3, "minecraft:chest_minecart");
    const auto original = first.minecarts().find(3);
    const auto skipped = first.stage({58});
    require(original && !first.minecarts().find(3), "the writer must start with new dimension identities");
    first.minecarts().publish(6, 3, "minecraft:chest_minecart");
    const auto abandoned = first.minecarts().find(3);
    bool isolated = false;
    std::thread reader([&] {
        isolated = first.minecarts().contains(original) && !first.publish(skipped);
    });
    reader.join();
    require(isolated, "a foreign writer may see only the old dimension and cannot publish this send");
    auto snapshot = first;
    require(!snapshot.publish(skipped) && snapshot.minecarts().contains(original),
            "a world copy must not inherit pending writes");
    require(!first.acceptLoadingScreen(1, 58) && first.acceptLoadingScreen(1, 37),
            "ingress must keep the previous ID during a native send");
    first.discard(skipped);
    require(!first.publish(skipped) && !first.acceptLoadingScreen(2, 58) &&
            first.minecarts().contains(original) && !first.minecarts().contains(abandoned),
            "an abandoned send must preserve the previous screen and actor generation");
    require(first.acceptLoadingScreen(1, 37) && first.acceptLoadingScreen(2, 37),
            "matching start and finish can pass");
    require(!first.acceptLoadingScreen(2, 37), "finished screen must not finish again");

    const auto outer = first.stage({58});
    first.minecarts().publish(6, 3, "minecraft:chest_minecart");
    const auto destination = first.minecarts().find(3);
    const auto inner = first.stage({std::nullopt});
    require(!first.minecarts().find(3), "a nested writer must have its own destination");
    first.discard(inner);
    require(first.minecarts().contains(destination) && first.publish(outer) &&
            first.minecarts().contains(destination) && !first.minecarts().contains(original) &&
            first.acceptLoadingScreen(1, 58),
            "nested cancellation must preserve the outer destination, including reused actor IDs");

    const auto superseded = first.stage({59});
    const auto latest = first.stage({37});
    require(first.publish(latest) && first.acceptLoadingScreen(2, 37),
            "a newer completed transition may reuse an earlier screen ID");
    require(!first.publish(superseded) && !first.acceptLoadingScreen(1, 59) &&
            !first.minecarts().find(3) && first.acceptLoadingScreen(1, std::nullopt),
            "a late outer return must not undo a completed nested transition");
    require(first.publish(first.stage({63})) && first.publish(first.stage({std::nullopt})) &&
            !first.acceptLoadingScreen(1, 63) && first.acceptLoadingScreen(2, std::nullopt),
            "an idless publication clears the outstanding screen");

    require(!ReadP2193DimensionChange(std::string_view(frame).substr(0, 18)),
            "truncated screen ID is invalid");
    frame[0] = '\x06';
    require(!ReadP2193DimensionChange(frame), "unverified custom dimensions must remain closed");
}

} // namespace magicstar::tests
