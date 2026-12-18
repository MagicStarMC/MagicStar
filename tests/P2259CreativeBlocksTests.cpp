#include "MagicStar/PacketAdapters/P2259/P2259CreativeBlocks.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

namespace magicstar::tests {
namespace {
using namespace packet_adapters;
using namespace std::string_view_literals;

constexpr auto air = "\0\0\0\0\0\0"sv;
constexpr auto jukebox = 0x5fb247a6U;
constexpr auto unknown = 0xffffffffU;

std::string item(std::uint32_t block) {
    // Signed item ID, fixed count, multibyte metadata and opaque data containing a hash-shaped sequence.
    std::string bytes("\xe7\3\x0b\0\x80\2"sv);
    wire::appendVarUInt32(bytes, (block & 0x80000000U) ? ~(block * 2) : block * 2);
    bytes.append("\6\0\xa0\xcc\xc4\x7d\xff"sv);
    return bytes;
}

std::string entry(std::uint32_t id, std::uint32_t block, std::uint32_t group) {
    std::string bytes;
    wire::appendVarUInt32(bytes, id);
    bytes.append(item(block));
    wire::appendVarUInt32(bytes, group);
    return bytes;
}

std::string groups(std::string_view first, std::string_view second) {
    std::string bytes("\2\1\5stone"sv);
    bytes.append(first).append("\6\0"sv).append(second);
    return bytes;
}

void expectProjected(std::string_view source, std::string_view expected) {
    std::string output = "keep";
    if (!p2259::ProjectCreativeBlocks(source, output) || output != expected)
        throw std::runtime_error("2259 creative projection changed the catalog unexpectedly");
}

void expectRejected(std::string_view source) {
    std::string output = "keep";
    if (p2259::ProjectCreativeBlocks(source, output) || output != "keep")
        throw std::runtime_error("2259 creative projection accepted an invalid catalog or wrote partial output");
}

std::string sizedCatalog(std::uint32_t block, std::size_t size) {
    auto bytes = groups(air, air) + '\1' + entry(42, block, 0);
    // Replace the final user-data slice and group index. The length near 8 MiB needs four bytes.
    bytes.resize(bytes.size() - 8);
    const auto payload = size - bytes.size() - 4 - 1;
    wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(payload));
    bytes.append(payload, '\0').push_back('\0');
    if (bytes.size() != size) throw std::runtime_error("incorrect creative budget fixture");
    return bytes;
}
} // namespace

void runP2259CreativeBlocksTests() {
    constexpr auto growing = 0x07d89310U;
    constexpr auto projected = 0x53073692U;
    expectProjected("\0\0"sv, "\0\0"sv);
    const auto shared = groups(item(jukebox), air) + '\2' + entry(313, 0, 1) + entry(0, jukebox, 0);
    expectProjected(shared, shared);

    const auto filtered = groups(air, item(jukebox)) + '\2' + entry(313, 0, 0) + entry(0, jukebox, 1);
    const auto mixed = [](std::uint32_t block) {
        return groups(item(block), item(jukebox)) + '\3' + entry(313, 0, 0) + entry(21, block, 1)
             + entry(0, jukebox, 1);
    };
    for (const auto& row : detail::kP2259TerrainReplacements) {
        const bool terrainOnly = row.source == 0x1afbb42cU || row.source == 0x3c5b1c4eU ||
                                 row.source == 0x9a9725e7U || row.source == 0xa3104205U;
        expectProjected(mixed(row.source), terrainOnly ? filtered : mixed(row.target));
    }
    expectProjected(mixed(unknown), filtered);
    expectProjected(groups(item(unknown), air) + '\1' + entry(1, unknown, 0), groups(air, air) + '\0');

    auto source = mixed(growing);
    for (std::size_t n = 0; n < source.size(); ++n) expectRejected(std::string_view(source).substr(0, n));
    expectRejected(source + '\0');
    if (!p2259::ProjectCreativeBlocks(source, source) || source != mixed(projected))
        throw std::runtime_error("2259 creative in-place projection failed");
    expectRejected("\x80\0\0"sv);
    expectRejected("\0\xff\xff\xff\xff\x0f"sv);
    expectRejected("\1\1\xff\xff\xff\xff\x10\0\0\0\0\0\0\0"sv);
    auto invalid = shared;
    invalid[1] = '\7';
    expectRejected(invalid);
    auto invalidAir = item(jukebox);
    invalidAir.replace(0, 2, 1, '\0');
    expectRejected(groups(invalidAir, air) + '\0');
    expectRejected(groups(air, air) + '\1' + entry(18, growing, 2));
    expectRejected(groups(air, air) + '\1' + entry(18, unknown, 2));
    expectRejected(groups(air, air) + '\2' + entry(18, jukebox, 1) + entry(18, unknown, 0));

    // Filtering across a VarUInt count boundary must leave the surviving IDs untouched.
    auto before = groups(air, air).append("\x80\1"sv) + entry(123, unknown, 0);
    auto after = groups(air, air) + '\x7f';
    for (unsigned id = 130; id < 257; ++id) {
        before.append(entry(id, growing, 1));
        after.append(entry(id, projected, 1));
    }
    expectProjected(before, after);
    constexpr auto budget = kP2225InventoryBodyBudget;
    expectProjected(sizedCatalog(growing, budget - 1), sizedCatalog(projected, budget));
    expectRejected(sizedCatalog(growing, budget));
    expectRejected(sizedCatalog(unknown, budget + 1));
}

} // namespace magicstar::tests
