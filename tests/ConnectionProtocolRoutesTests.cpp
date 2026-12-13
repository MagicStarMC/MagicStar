#include "MagicStar/ConnectionProtocolRoutes.h"
#include "MagicStar/ProtocolRegistry.h"
#include "MagicStar/Runtime/IngressConnections.h"
#include "MagicStar/Runtime/P2193WorldPublication.h"

#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace magicstar::tests {
namespace {

void require(bool condition, char const* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

struct FixturePeer {};
struct FixtureIngress {
    std::weak_ptr<FixturePeer> peer;
    SessionIdentity identity;
    std::uint64_t sequence = 0;
    int protocol = 0;
    LatestLoginState loginState = LatestLoginState::None;
    P2193WorldPublication p2193World{};
};
using FixtureConnections = IngressConnections<FixturePeer, FixtureIngress>;

void checkIngressOwnership() {
    using Identity = IngressIdentityStatus;
    using Removal = IngressGenerationRemoval;
    using Phase = LatestLoginState;
    require(UsesLegacyWorldIdentity(2259) && !OwnsLatestIngress(2259, Phase::None) &&
                OwnsLatestIngress(2259, Phase::AwaitingLogin) && OwnsLatestIngress(2259, Phase::Prepared) &&
                OwnsLatestIngress(2259, Phase::Forwarded) && OwnsLatestIngress(2259, Phase::Closing) &&
                !OwnsLatestIngress(2225, Phase::Forwarded),
            "only admitted 2259 peers own translation through teardown, native 2225 peers never do");
    const SessionIdentity owner{"same-owner", "first-token"};
    const SessionIdentity replaced{"same-owner", "new-token"};
    FixtureConnections connections;
    auto original = std::make_shared<FixturePeer>();
    const auto first = connections.bind(original, {{}, owner, 0, 2193, Phase::Forwarded});
    require(first && !connections.bind(original, {{}, owner, 0, 2193}),
            "one raw peer may bind only once");
    const FixtureConnections::Selection claim{2193, *first, original, owner};
    auto alias = std::shared_ptr<FixturePeer>(original.get(), [](FixturePeer*) {});
    require(connections.findUnique(claim) &&
                !connections.findExact({2193, *first, alias, owner}) &&
                !connections.findExact({2193, *first + 1, original, owner}) &&
                !connections.findExact({2168, *first, original, owner}),
            "the pointer, shared owner, sequence and protocol all identify the claim");

    auto replacement = std::make_shared<FixturePeer>();
    const auto next = connections.bind(replacement, {{}, replaced, 0, 2168, Phase::Forwarded});
    require(next && *next > *first && connections.findUnique(claim) &&
                connections.findIdentity(replaced).status == Identity::Unique,
            "the same owner may have disjoint connection tokens");
    auto collision = std::make_shared<FixturePeer>();
    const auto collidingSequence = connections.bind(collision, {{}, owner, 0, 2225});
    require(collidingSequence && connections.findIdentity(owner).status == Identity::Collision &&
                !connections.findUnique(claim) && connections.findExact(claim),
            "all protocols count toward ambiguity while exact teardown stays possible");
    require(connections.eraseExact(claim) == Removal::IdentityRetained &&
                connections.eraseExact(claim) == Removal::Unmatched &&
                connections.findIdentity(owner).status == Identity::Unique,
            "closing one generation preserves a second binding of the same identity");
    auto rebinding = connections.bind(alias, {{}, owner, 0, 2193, Phase::Prepared});
    require(rebinding && *rebinding > *collidingSequence && !connections.findExact(claim),
            "a callback from a removed owner cannot act on a reused address");
    collision.reset();
    require(connections.findIdentity(owner).status == Identity::Collision,
            "an expired collision remains visible until the designated purge");
    connections.purgeExpired([](SessionIdentity const&) {
        require(false, "an expired collision cannot retire a live identity");
    });
    const FixtureConnections::Selection terminal{2193, *rebinding, alias, owner};
    require(connections.findUnique(terminal), "purge must remove weak-expired reverse entries");

    auto passive = std::make_shared<FixturePeer>();
    const auto witness = connections.bind(passive, {{}, owner, 0, 2225});
    require(witness.has_value(), "bind a live native collision witness");
    auto unadmitted = std::make_shared<FixturePeer>();
    require(connections.bind(unadmitted, {{}, {"passive", "token"}, 0, 2168}).has_value(),
            "bind a passive 2168 ingress record");
    require(connections.hasLoginOwners() && connections.closeForShutdown() == 4,
            "stop retains every live identity including collision witnesses");
    const auto* pending = connections.findExact(terminal);
    require(pending && pending->loginState == Phase::Closing && connections.hasLoginOwners() &&
                !connections.findUnique(terminal) && connections.findIdentity(owner).status == Identity::Collision,
            "terminal delivery must refuse an ambiguous retained 2193 owner");
    const FixtureConnections::Selection legacy{2168, *next, replacement, replaced};
    require(connections.findExact(legacy)->loginState == Phase::Closing &&
                connections.findPeer(unadmitted.get())->loginState == Phase::None,
            "owned 2168 routes enter closing and passive guards remain passive");
    require(connections.eraseExact({2225, *witness, passive, owner}) == Removal::IdentityRetained &&
                connections.findUnique(terminal), "exact native close releases only its own collision witness");
    require(connections.eraseExact(terminal) == Removal::LastIdentityBinding &&
                connections.eraseExact(legacy) == Removal::LastIdentityBinding && !connections.hasLoginOwners(),
            "closing generations retire independently without admitting passive peers");
}

void checkIngressCapacity() {
    FixtureConnections connections;
    std::vector<std::shared_ptr<FixturePeer>> live;
    const SessionIdentity owner{"distinct-peer", "shared-token"};
    for(std::size_t i = 0; i < FixtureConnections::Capacity; ++i) {
        live.push_back(std::make_shared<FixturePeer>());
        require(connections.bind(live.back(), {{}, owner, 0, 2225}).has_value(),
                "bind each tracked address up to the ingress limit");
    }
    auto spare = std::make_shared<FixturePeer>();
    require(!connections.bind(spare, {{}, owner, 0, 2225}), "reject a live record above the limit");
    live.back().reset();
    connections.purgeExpired([](SessionIdentity const&) {
        require(false, "an expired slot cannot retire a multiply bound identity");
    });
    require(connections.bind(spare, {{}, owner, 0, 2225}) == FixtureConnections::Capacity + 1,
            "reclaim an expired slot and keep the sequence monotonic");
    const auto erased = connections.eraseIdentity(owner);
    require(erased.count == FixtureConnections::Capacity && connections.clear() == 0 &&
                connections.findIdentity(owner).status == IngressIdentityStatus::Missing,
            "identity removal drains all indexed records without leaving orphans");
}

void checkExpiredIngressRetirement() {
    const SessionIdentity oldIdentity{"player", "previous"};
    const SessionIdentity newIdentity{oldIdentity.ownerKey, "replacement"};
    FixtureConnections connections;
    SessionMap<std::string> sessions;
    std::vector<SessionIdentity> retired;
    const auto sweep = [&] {
        connections.purgeExpired([&](SessionIdentity const& identity) {
            retired.push_back(identity);
            require(sessions.erase(identity.ownerKey, identity.connectionToken),
                    "the last binding must retire its authenticated session");
        });
    };
    auto peer = std::make_shared<FixturePeer>();
    auto witness = std::make_shared<FixturePeer>();
    const auto first = connections.bind(peer, {{}, oldIdentity, 0, 2168, LatestLoginState::Forwarded});
    require(first && connections.bind(witness, {{}, oldIdentity, 0, 2225}),
            "fixture needs an owned peer and a passive collision witness");
    require(sessions.begin(oldIdentity.ownerKey, 2168, oldIdentity.connectionToken) == SessionInsertResult::Inserted &&
                sessions.markAuthenticated(oldIdentity.ownerKey, oldIdentity.connectionToken),
            "fixture must have an authenticated session");
    peer.reset();
    sweep();
    require(retired.empty() && sessions.contains(oldIdentity.ownerKey) && connections.findPeer(witness.get()),
            "the live witness keeps the session after the first expiry");
    witness.reset();
    sweep();
    sweep();
    require(retired == std::vector{oldIdentity} && !sessions.contains(oldIdentity.ownerKey) &&
                connections.findIdentity(oldIdentity).status == IngressIdentityStatus::Missing,
            "expiry must retire the old identity exactly once");
    auto replacement = std::make_shared<FixturePeer>();
    const auto next = connections.bind(replacement, {{}, newIdentity, 0, 2193, LatestLoginState::Forwarded});
    require(next && *next > *first &&
                sessions.begin(newIdentity.ownerKey, 2193, newIdentity.connectionToken) == SessionInsertResult::Inserted &&
                sessions.markAuthenticated(newIdentity.ownerKey, newIdentity.connectionToken) &&
                !sessions.erase(oldIdentity.ownerKey, oldIdentity.connectionToken),
            "a fresh version and token must admit the owner and reject stale cleanup");
}

void checkLegacyMinecartIdentity() {
    using namespace packet_adapters;
    using Disposition = P2193WorldSendDisposition;
    constexpr auto start = DescribeP2193WorldPacket(11);
    constexpr auto actorData = DescribeP2193WorldPacket(39);
    constexpr std::string_view chest = "minecraft:chest_minecart";
    const SessionIdentity owner{"player", "first-token"};
    FixtureConnections connections;
    const auto peer = std::make_shared<FixturePeer>();
    const auto sequence = connections.bind(peer, {{}, owner, 0, 2193, LatestLoginState::Forwarded});
    require(sequence.has_value(), "bind a 2193 generation");
    const FixtureConnections::Selection expected{2193, *sequence, peer, owner};
    auto* record = connections.findUnique(expected);
    require(record != nullptr, "the 2193 generation is current");
    auto& world = record->p2193World;
    P2193PreparedWorldPayload payload{.announcedRuntimeId = 42};
    require(world.commit(start, true, world.select(start, true), payload) == Disposition::Forward,
            "publish StartGame before actor data");

    world.minecarts().publish(7, 12, chest);
    const auto first = world.select(actorData, true, 12);
    require(first.minecart && world.minecarts().contains(first.minecart) &&
                world.commit(actorData, true, first, payload) == Disposition::Forward &&
                !world.select(actorData, true, 99).minecart,
            "capture only the tracked minecart and commit its display block update");
    world.minecarts().remove(7);
    require(!world.minecarts().contains(first.minecart) &&
                world.commit(actorData, true, first, payload) == Disposition::Skip,
            "remove invalidates a pending update");
    world.minecarts().publish(7, 12, chest);
    const auto readded = world.select(actorData, true, 12);
    require(readded.minecart && !world.minecarts().contains(first.minecart),
            "remove and re-add with the same IDs cannot restore the old identity");

    world.minecarts().publish(7, 13, chest);
    const auto reassigned = world.select(actorData, true, 13);
    require(reassigned.minecart && !world.minecarts().contains(readded.minecart) &&
                !world.select(actorData, true, 12).minecart,
            "a reused unique ID invalidates its previous runtime");
    world.minecarts().publish(8, 13, chest);
    const auto reusedRuntime = world.select(actorData, true, 13);
    require(reusedRuntime.minecart && !world.minecarts().contains(reassigned.minecart),
            "a reused runtime ID invalidates its previous unique ID");
    std::string incomingType = "minecraft:hopper_minecart";
    world.minecarts().publish(8, 13, incomingType);
    const auto hopper = world.select(actorData, true, 13);
    incomingType.front() = 'x';
    require(hopper.minecart && hopper.minecart->display.actor_type == "minecraft:hopper_minecart" &&
                hopper.minecart->display.runtime_id == 13 && reusedRuntime.minecart->display.actor_type == chest &&
                world.commit(actorData, true, reusedRuntime, payload) == Disposition::Skip,
            "equal wire IDs cannot restore the old type, and the published type survives its source buffer");
    world.minecarts().publish(8, 13, "minecraft:horse");
    require(!world.select(actorData, true, 13).minecart &&
                world.commit(actorData, true, hopper, payload) == Disposition::Skip,
            "a validated non-minecart announcement clears a conflicting association");

    world.minecarts().publish(8, 13, chest);
    const auto oldDimension = world.select(actorData, true, 13);
    world.minecarts().clear();
    require(!world.minecarts().contains(oldDimension.minecart) &&
                world.commit(actorData, true, oldDimension, payload) == Disposition::Skip,
            "a dimension transition discards prior actor updates");
    world.minecarts().publish(8, 13, chest);
    const auto oldConnection = world.select(actorData, true, 13);
    require(connections.eraseExact(expected) == IngressGenerationRemoval::LastIdentityBinding,
            "retire the original 2193 connection");
    const auto next = connections.bind(peer, {{}, owner, 0, 2193, LatestLoginState::Forwarded});
    require(next && !connections.findUnique(expected), "the old captured connection cannot be committed");
    auto* replacement = connections.findUnique({2193, *next, peer, owner});
    require(replacement != nullptr, "find the replacement generation");
    replacement->p2193World.minecarts().publish(8, 13, chest);
    require(!replacement->p2193World.minecarts().contains(oldConnection.minecart),
            "even the same pair of actor IDs on the new connection cannot reuse the old snapshot");
}

} // namespace

void runConnectionProtocolRoutesTests() {
    checkIngressOwnership();
    checkIngressCapacity();
    checkExpiredIngressRetirement();
    checkLegacyMinecartIdentity();
    using Insert = ProtocolRouteInsertResult;
    using State  = ProtocolRouteState;

    ConnectionProtocolRoutes routes;
    require(routes.bind("owner", "original", 1001) == Insert::Inserted, "initial route did not bind");
    auto awaiting = routes.lookup("owner", "original");
    require(awaiting && awaiting->protocol == 1001 && awaiting->state == State::AwaitingLogin,
            "bound route lost its negotiated protocol or initial state");

    require(!routes.prepareLogin("owner", "other", 1001), "foreign token prepared login");
    require(!routes.prepareLogin("owner", "original", 2225), "different protocol prepared login");
    require(!routes.activate("owner", "other", 1001), "foreign token activated routing");
    require(!routes.activate("owner", "original", 2225), "different protocol activated routing");
    require(routes.prepareLogin("owner", "original", 1001), "valid login preparation failed");
    auto prepared = routes.lookup("owner", "original");
    require(prepared && prepared->protocol == 1001 && prepared->state == State::LoginPrepared,
            "login preparation did not advance the route");
    require(!routes.prepareLogin("owner", "original", 1001), "prepared route accepted a second login");
    require(!routes.activate("owner", "original", 2225), "prepared route activated for a different protocol");
    require(routes.activate("owner", "original", 1001), "prepared route did not activate");
    auto active = routes.lookup("owner", "original");
    require(active && active->protocol == 1001 && active->state == State::Routing,
            "routing lost the negotiated protocol or active state");
    require(!routes.activate("owner", "original", 1001), "active route accepted a second activation");

    require(routes.markClosing("owner", "original"), "route did not enter closing");
    auto closing = routes.lookup("owner", "original");
    require(closing && closing->state == State::Closing, "closing phase was not retained");
    require(!routes.prepareLogin("owner", "original", 1001)
                && !routes.activate("owner", "original", 1001),
            "closing route became usable again");
    require(routes.erase("owner", "original") && routes.empty(), "close did not release the route");

    require(routes.bind("owner", "replacement", 2225) == Insert::Inserted, "owner could not bind a new route");
    require(!routes.lookup("owner", "original") && !routes.markClosing("owner", "original")
                && !routes.erase("owner", "original") && !routes.activate("owner", "original", 2225),
            "stale connection affected the replacement route");
    require(routes.activate("owner", "replacement", 2225), "replacement could not activate directly");
    auto replacement = routes.lookup("owner", "replacement");
    require(replacement && replacement->protocol == 2225 && replacement->state == State::Routing,
            "replacement route inherited stale metadata");

    require(routes.bind("next-owner", "next-token", 1001) == Insert::Inserted, "second owner could not bind");
    routes.clear();
    require(routes.empty() && !routes.lookup("owner", "replacement") && !routes.lookup("next-owner", "next-token"),
            "route reset left old connection metadata");
    require(routes.bind("owner", "after-reset", 2225) == Insert::Inserted, "reset did not release the owner");
}

} // namespace magicstar::tests
