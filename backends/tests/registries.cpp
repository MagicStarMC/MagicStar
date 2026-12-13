// clang++ -std=c++20 -O1 -Ibackends/2640/src -Ibackends/common/src backends/tests/registries.cpp -o registries.exe
// Run: registries.exe path/to/p1001-client-items.bin
// Use a local protocol-2225 item registry and existing mapping data to
// reconstruct full test registries, deliberately in non-native order. No captures.
#include "MagicStar/PacketAdapters/FixtureEnvelope.h"
#include "MagicStar/PacketAdapters/P2168ItemRegistryData.h"
#include "MagicStar/PacketAdapters/P2168ItemRegistryToP2225.h"
#include "MagicStar/PacketAdapters/P2193ItemRegistry.h"
#include "MagicStar/PacketAdapters/P2193ItemRegistryToP2225.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace magicstar::packet_adapters;
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error("line " + std::to_string(__LINE__) + ": " #expr); } while (false)
using Row = detail::P2225ItemRegistryEntryView;
std::optional<std::string> digest(std::string_view data) {
    return sha256Hex(std::span(reinterpret_cast<const std::uint8_t*>(data.data()), data.size()));
}
template<class Binding>
void checkRoundTrips(const std::vector<Row>& rows, const Binding& binding) {
    for (const auto& row : rows) {
        const auto id = binding.ToBackendItemId(row.item_id);
        CHECK(id && binding.ToClientItemId(*id) == row.item_id);
        CHECK(binding.FindBackendItemId(row.name) == id);
    }
    CHECK(binding.ToBackendItemId(0) == 0 && binding.ToClientItemId(0) == 0);
    CHECK(!binding.ToBackendItemId(0x8000) && !binding.ToClientItemId(-0x8001));
}
int main(int argc, char** argv) try {
    if (argc != 2) {
        std::cerr << "Usage: registries.exe <path to local protocol-2225 p1001-client-items.bin>\n";
        return 2;
    }
    const std::filesystem::path path(argv[1]);
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("Cannot open local 2225 item registry: " + path.string());
    constexpr std::streamsize size = 113566;
    if (input.tellg() != size)
        throw std::runtime_error("Expected a 113566-byte 2225 registry body, not a packet capture.");
    input.seekg(0);
    std::string source(static_cast<std::size_t>(size), '\0');
    if (!input.read(source.data(), size)) throw std::runtime_error("Incomplete 2225 item registry.");
    if (digest(source) != "43a9ef888f7d13911c9203daf5a533000cdb62602a2886d54ffc2e4bea70e71b")
        throw std::runtime_error("Unexpected 2225 item registry SHA-256; use the pinned vanilla catalog.");
    std::vector<Row> rows;
    CHECK(detail::ReadP2225ItemRegistry(source, rows) == ItemRegistryStatus::Converted);
    CHECK(rows.size() == 2080);
    std::ranges::sort(rows, {}, &Row::name);
    std::string older;
    wire::appendVarUInt32(older, detail::kP2168ToP2225ItemCount);
    for (const auto& fact : detail::kP2168ItemRegistryFacts) {
        if (fact.target_id == 0) continue;
        const auto row = std::ranges::lower_bound(rows, fact.name, {}, &Row::name);
        CHECK(row != rows.end() && row->name == fact.name && row->item_id == fact.source_id);
        const auto offset = older.size() + (row->name.data() + row->name.size() - row->raw_entry.data());
        older.append(row->raw_entry);
        const auto bits = static_cast<std::uint16_t>(fact.target_id);
        older[offset] = static_cast<char>(bits & 0xffU);
        older[offset + 1] = static_cast<char>(bits >> 8);
    }
    P2168PreparedItemRegistryToP2225 result2168;
    CHECK(PrepareP2168ItemRegistryToP2225(older, digest, result2168) == ItemRegistryStatus::Converted);
    CHECK(digest(result2168.body) == detail::kP2225CanonicalP2168CommonItemsSha256);
    CHECK(detail::ReadP2225ItemRegistry(result2168.body, rows) == ItemRegistryStatus::Converted);
    CHECK(rows.size() == 1976 && result2168.binding);
    checkRoundTrips(rows, *result2168.binding);
    std::cout << "2168 -> 2225: " << rows.size() << " rows, SHA-256, names, IDs round-trip OK\n";
    P2193PreparedItemRegistry p2193;
    CHECK(PrepareP2193ItemRegistry(source, digest, p2193) == ItemRegistryStatus::Converted);
    P2193PreparedItemRegistryToP2225 result2193;
    CHECK(PrepareP2193ItemRegistryToP2225(p2193.body, digest, result2193) == ItemRegistryStatus::Converted);
    CHECK(digest(result2193.body) == detail::kP2225CanonicalCommonItemsSha256);
    CHECK(detail::ReadP2225ItemRegistry(result2193.body, rows) == ItemRegistryStatus::Converted);
    CHECK(rows.size() == 2076 && result2193.binding);
    checkRoundTrips(rows, *result2193.binding);
    std::cout << "2193 -> 2225: " << rows.size() << " rows, SHA-256, names, IDs round-trip OK\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
