#include "MagicStar/PacketAdapters/P2259/P2259CraftingBlocks.h"
#include "MagicStar/Runtime/P2259RecipeDelivery.h"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_view_literals;

constexpr auto growing = 0x07d89310U;
constexpr auto grown = 0x53073692U;
constexpr auto shrinking = 0x5d4a5ee5U;
constexpr auto shrunk = 0x00e7420cU;
constexpr auto jukebox = 0x5fb247a6U;
constexpr auto unknown = 0xffffffffU;
constexpr auto named = "\1\4name\5stone\0\2"sv;
constexpr auto tag = "\1\10item_tag\3log\xfe\xff\3\4"sv;
constexpr auto molang = "\1\6molang\3q.x\2\0\2"sv;
constexpr auto uuid = "1234567890abcdef"sv;
// Potion and container mixes, a reducer with two outputs, clear flag.
constexpr auto tail = "\1\x80\1\0\1\4\6\0\1\2\4\6\1\x80\x80\10\2\4\2\7\6\1"sv;

std::string product(std::uint32_t hash) {
    std::string bytes("\xe7\3\4\0\x80\2"sv);
    wire::appendVarUInt32(bytes, (hash & 0x80000000U) ? ~(hash * 2) : hash * 2);
    // A hash-shaped sequence in user data must remain opaque.
    return bytes.append("\6\0\xa0\xcc\xc4\x7d\xff"sv);
}

std::string shaped(std::uint32_t id, std::initializer_list<std::string_view> outputs) {
    std::string bytes("\4grid\2\2\1"sv);
    bytes.append(named);
    wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(outputs.size()));
    for (auto item : outputs) bytes.append(item);
    bytes.append(uuid).append("\5table\0\1\1\0\1\2"sv).append(tag).append(molang);
    wire::appendVarUInt32(bytes, id);
    return bytes;
}

std::string shapeless(std::uint32_t id, std::uint32_t hash, std::string_view unlock) {
    std::string bytes("\3mix\1"sv);
    bytes.append(tag).push_back('\1');
    bytes.append(product(hash)).append(uuid).append("\5table\2"sv).append(unlock);
    wire::appendVarUInt32(bytes, id);
    return bytes;
}

std::string smithing(std::string_view output, std::uint32_t id) {
    std::string bytes("\5smith"sv);
    bytes.append(named).append(tag).append(molang).append(output).append("\5table"sv);
    wire::appendVarUInt32(bytes, id);
    return bytes;
}

std::string mixed(std::uint32_t first, std::uint32_t second) {
    std::string bytes;
    bytes += '\1' + shaped(2507, {product(first), product(0), product(second)});
    bytes += '\1' + shapeless(2819, first, "\0"sv);
    bytes.push_back('\1');
    bytes.append(uuid).append("\x81\1"sv);
    bytes += '\1' + shapeless(1001, second, "\1\4\0"sv);
    bytes += '\1' + shapeless(2002, first, "\1\6\0"sv);
    bytes += '\1' + shaped(3003, {product(second)});
    bytes += '\1' + smithing(product(first), 4004);
    bytes += '\1' + smithing({}, 5005);
    return bytes.append(tail);
}

std::string onlyShaped(std::string family) {
    return family.append(7, '\0').append(tail);
}

std::string sizedPacket(std::uint32_t hash, std::size_t size) {
    auto item = product(hash);
    item.resize(item.size() - 7); // Replace opaque data with a slice near the 8 MiB limit.
    const auto fixedBytes = onlyShaped('\1' + shaped(21, {item})).size();
    const auto length = size - fixedBytes - 4;
    wire::appendVarUInt32(item, static_cast<std::uint32_t>(length));
    item.append(length, '\0');
    return onlyShaped('\1' + shaped(21, {item}));
}

void expectProjected(std::string_view source, std::string_view expected) {
    std::string output = "keep";
    if (!p2259::ProjectCraftingBlocks(source, output) || output != expected)
        throw std::runtime_error("2259 crafting projection changed recipe bytes or family counts");
}

void expectRejected(std::string_view source) {
    P2168RecipeCatalog names;
    std::string output = "keep";
    if (!names.Insert("old") || p2259::ProjectCraftingBlocks(source, output, &names) || output != "keep" ||
        !names.Contains("old") || names.Contains("grid") || names.Contains("mix") || names.Contains("smith"))
        throw std::runtime_error("2259 rejected crafting packet changed output or recipe names");
}

void expectUnlocks(const P2168RecipeCatalog& names, std::string_view expected) {
    constexpr auto unlocks = "\2\0\0\0\6\3mix\4grid\5smith\3mix\5ghost\0"sv;
    std::string output;
    if (ConvertP2225RecipeUnlocksToP2168(unlocks, names, output) != P2225InventoryConversionStatus::Converted ||
        output != expected)
        throw std::runtime_error("2259 unlocks disagree with the retained recipes");
}

struct RecipeFrame {
    int id;
    std::string bytes;
    RecipeFrame(int id, std::string_view body) : id(id), bytes(body) {}
    RecipeFrame(const RecipeFrame& original, std::string body) : id(original.id), bytes(std::move(body)) {}
    std::string_view body() const { return bytes; }
};

void checkRecipeDelivery() {
    using Delivery = RecipeDelivery<RecipeFrame, P2168RecipeCatalog>;
    using Traffic = RecipeTraffic;
    Delivery delivery;
    bool live = true;
    const auto withCurrent = [&](auto transition) { return live && transition(delivery); };
    constexpr auto query = "\2\0\0\0\2\4grid\5smith"sv;
    const auto unlock = std::make_shared<const RecipeFrame>(199, query);
    const auto malformed = std::make_shared<const RecipeFrame>(199, query.substr(0, 7));
    const auto directory = std::make_shared<const RecipeFrame>(52, mixed(unknown, unknown));
    const auto replacement = std::make_shared<const RecipeFrame>(52, onlyShaped('\1' + shaped(1, {product(growing)})));
    const auto deferred = [](const RecipeFrame&) -> bool {
        throw std::runtime_error("2259 sent a deferred packet out of turn");
    };
    if (!DispatchP2259Recipes(41, Traffic::Unlocks, malformed, withCurrent, deferred) ||
        !DispatchP2259Recipes(41, Traffic::Unlocks, unlock, withCurrent, deferred))
        throw std::runtime_error("2259 refused an early unlock");

    std::vector<RecipeFrame> sent;
    const auto send = [&](const RecipeFrame& outgoing) {
        if (sent.empty()) {
            if (delivery.ownedLastCommittedCatalog() ||
                !DispatchP2259Recipes(41, Traffic::Directory, replacement, withCurrent, deferred) ||
                !DispatchP2259Recipes(41, Traffic::Unlocks, unlock, withCurrent, deferred))
                throw std::runtime_error("2259 exposed an uncommitted directory during reentry");
        }
        sent.push_back(outgoing);
        return true;
    };
    if (!DispatchP2259Recipes(41, Traffic::Directory, directory, withCurrent, send) ||
        sent.size() != 4 || sent[0].id != 52 || sent[1].id != 199 || sent[2].id != 52 || sent[3].id != 199 ||
        sent[1].bytes != "\2\0\0\0\1\5smith"sv || sent[2].bytes != onlyShaped('\1' + shaped(1, {product(grown)})) ||
        sent[3].bytes != "\2\0\0\0\1\4grid"sv || DispatchP2259Recipes(42, Traffic::Unlocks, unlock, withCurrent, deferred))
        throw std::runtime_error("2259 unlocked a stale, rejected or out-of-order recipe");

    const auto committed = delivery.ownedLastCommittedCatalog();
    if (!committed || DispatchP2259Recipes(41, Traffic::Directory, directory, withCurrent,
            [&](const RecipeFrame&) { live = false; return true; }) ||
        delivery.ownedLastCommittedCatalog() != committed)
        throw std::runtime_error("2259 replaced a committed catalog after the connection retired");
    delivery.close();
    live = true;
    if (DispatchP2259Recipes(41, Traffic::Unlocks, unlock, withCurrent, deferred))
        throw std::runtime_error("2259 resumed a closed recipe queue");

    Delivery fresh;
    const auto rejoined = [&](auto transition) { return transition(fresh); };
    if (!DispatchP2259Recipes(42, Traffic::Unlocks, unlock, rejoined, deferred) ||
        DispatchP2259Recipes(42, Traffic::Directory, directory, rejoined, [](const RecipeFrame&) { return false; }) ||
        fresh.ownedLastCommittedCatalog())
        throw std::runtime_error("2259 committed an uncertain native send after rejoining");
    fresh.close();
    Delivery invalid;
    if (DispatchP2259Recipes(43, Traffic::Directory, std::make_shared<const RecipeFrame>(52, "bad"),
            [&](auto transition) { return transition(invalid); }, deferred))
        throw std::runtime_error("2259 delivered an invalid directory");
}

void checkRecipeCatalogs() {
    P2168RecipeCatalog first, second;
    std::string output;
    // The unnamed multi recipe follows a rejected mix. Only smithing trim survives by name.
    if (!p2259::ProjectCraftingBlocks(mixed(unknown, unknown), output, &first))
        throw std::runtime_error("2259 filtered catalog failed");
    expectUnlocks(first, "\2\0\0\0\1\5smith"sv);
    constexpr auto noUnlocks = "\1\0\0\0\0"sv;
    if (ConvertP2225RecipeUnlocksToP2168(noUnlocks, first, output) != P2225InventoryConversionStatus::Converted ||
        output != noUnlocks)
        throw std::runtime_error("2259 empty unlock list changed");
    constexpr auto truncated = "\1\0\0\0\2\5smith\4gri"sv;
    if (ConvertP2225RecipeUnlocksToP2168(truncated, first, output) != P2225InventoryConversionStatus::Malformed ||
        output != noUnlocks)
        throw std::runtime_error("2259 truncated unlock list leaked partial output");

    auto grid = onlyShaped('\2' + shaped(1, {product(jukebox)}) + shaped(2, {product(jukebox)}));
    if (!p2259::ProjectCraftingBlocks(grid, grid, &second))
        throw std::runtime_error("2259 duplicate recipe names failed");
    expectUnlocks(second, "\2\0\0\0\1\4grid"sv);

    // This update retains mix and smith, while grid must survive from the previous packet.
    auto append = mixed(growing, unknown);
    append.back() = '\0';
    if (!p2259::ProjectCraftingBlocks(append, output, &second))
        throw std::runtime_error("2259 recipe catalog append failed");
    expectUnlocks(second, "\2\0\0\0\4\3mix\4grid\5smith\3mix"sv);
    expectUnlocks(first, "\2\0\0\0\1\5smith"sv);

    if (!p2259::ProjectCraftingBlocks(grid, output, &second))
        throw std::runtime_error("2259 recipe catalog replacement failed");
    expectUnlocks(second, "\2\0\0\0\1\4grid"sv);
    std::string empty(12, '\0');
    empty.back() = '\1';
    if (!p2259::ProjectCraftingBlocks(empty, output, &second))
        throw std::runtime_error("2259 empty recipe catalog failed");
    expectUnlocks(second, "\2\0\0\0\0"sv);

    const std::string fullName(kP2225InventoryBodyBudget, 'x');
    if (!second.Insert(fullName) || p2259::ProjectCraftingBlocks(append, output, &second) ||
        output != empty || !second.Contains(fullName) || second.Contains("mix") || second.Contains("smith"))
        throw std::runtime_error("2259 recipe catalog overflow did not roll back");
}
} // namespace

void runP2259CraftingBlocksTests() {
    checkRecipeCatalogs();
    checkRecipeDelivery();
    const std::string empty(12, '\0');
    expectProjected(empty, empty);
    const auto shared = mixed(jukebox, 0);
    expectProjected(shared, shared);
    auto source = mixed(growing, shrinking);
    const auto expected = mixed(grown, shrunk);
    expectProjected(source, expected);
    for (std::size_t n = 0; n < source.size(); ++n) expectRejected(std::string_view(source).substr(0, n));
    expectRejected(source + '\0');
    if (!p2259::ProjectCraftingBlocks(source, source) || source != expected)
        throw std::runtime_error("2259 crafting in-place projection failed");

    const auto unavailable = std::string(2, '\0') + '\1' + std::string(uuid) + "\x81\1" +
                             std::string(4, '\0') + '\1' + smithing({}, 5005) + std::string(tail);
    expectProjected(mixed(unknown, unknown), unavailable);
    for (auto alias : {0x1afbb42cU, 0x3c5b1c4eU, 0x9a9725e7U, 0xa3104205U})
        expectProjected(mixed(alias, alias), unavailable);
    for (const auto& row : detail::kP2259TerrainReplacements)
        if (row.target != jukebox) expectProjected(mixed(row.source, 0), mixed(row.target, 0));

    // Drop the whole multi-output recipe, including an already projected result.
    auto before = '\1' + shaped(19, {product(growing), product(unknown), product(jukebox)});
    expectProjected(onlyShaped(before), onlyShaped(std::string(1, '\0')));
    before.replace(0, 1, "\x80\1"sv);
    std::string after(1, '\x7f');
    for (unsigned id = 9876; id < 10003; ++id) {
        before.append(shaped(id, {product(growing)}));
        after.append(shaped(id, {product(grown)}));
    }
    expectProjected(onlyShaped(before), onlyShaped(after));

    auto invalidAir = product(growing);
    invalidAir.replace(0, 2, 1, '\0');
    expectRejected(onlyShaped('\1' + shaped(1024, {product(unknown), invalidAir})));
    auto invalid = mixed(unknown, growing);
    invalid.back() = '\2';
    expectRejected(invalid);
    invalid = shared;
    invalid[invalid.find(named)] = '\2';
    expectRejected(invalid);
    invalid = shared;
    invalid[6] = '\4'; // Grid dimensions disagree with ingredient count.
    expectRejected(invalid);
    expectRejected('\x80' + empty);
    expectRejected("\xff\xff\xff\xff\x10"sv);
    constexpr auto budget = kP2225InventoryBodyBudget;
    expectProjected(sizedPacket(growing, budget - 1), sizedPacket(grown, budget));
    expectRejected(sizedPacket(growing, budget));
    expectRejected(sizedPacket(unknown, budget + 1));
}

} // namespace magicstar::tests
