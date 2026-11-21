#include "MagicStar/ConnectionProtocolRoutes.h"

#include <stdexcept>

namespace magicstar::tests {
namespace {

void require(bool condition, char const* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

} // namespace

void runConnectionProtocolRoutesTests() {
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
