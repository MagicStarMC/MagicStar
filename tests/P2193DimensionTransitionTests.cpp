#include "MagicStar/Runtime/P2193DimensionTransition.h"

#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

} // namespace

void runP2193DimensionTransitionTests() {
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
    first.publish(*change);
    require(!first.acceptLoadingScreen(1, std::nullopt), "idless reply cannot acknowledge an active ID");
    require(!first.acceptLoadingScreen(2, 38), "reply to a different ID must not consume the active ID");
    require(!replacement.acceptLoadingScreen(1, 37), "replacement connection cannot use the old ID");
    require(first.acceptLoadingScreen(1, 37) && first.acceptLoadingScreen(2, 37),
            "matching start and finish can pass");
    require(!first.acceptLoadingScreen(2, 37), "finished screen must not finish again");

    require(!ReadP2193DimensionChange(std::string_view(frame).substr(0, 18)),
            "truncated screen ID is invalid");
    frame[0] = '\x06';
    require(!ReadP2193DimensionChange(frame), "unverified custom dimensions must remain closed");
}

} // namespace magicstar::tests
