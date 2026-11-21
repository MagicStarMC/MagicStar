#include "MagicStar/Runtime/P2193DimensionTransition.h"
#include "MagicStar/Runtime/P2193RecipePublication.h"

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
    using RecipeCatalog = packet_adapters::P2193RecipeCatalog;
    P2193RecipePublication recipes;
    const auto empty = recipes.snapshot();
    require(empty && !*empty, "an unadvertised directory has no bound catalog");
    auto firstCatalog = std::make_shared<const RecipeCatalog>();
    require(!recipes.finish(firstCatalog) && recipes.begin({}), "a catalog must be prepared before publication");
    require(!recipes.snapshot() && !recipes.begin({}), "reentrant unlocks cannot observe a pending directory");
    require(recipes.finish(firstCatalog) && recipes.snapshot() == std::optional{firstCatalog},
            "after native send the catalog becomes the published one");
    auto replacementCatalog = std::make_shared<const RecipeCatalog>();
    require(!recipes.begin({}) && recipes.begin(firstCatalog) && recipes.finish(replacementCatalog),
            "stale catalog preparation cannot replace the current one");
    require(!recipes.begin(firstCatalog), "an unlock selected against the old directory cannot use the replacement");

}

} // namespace magicstar::tests
