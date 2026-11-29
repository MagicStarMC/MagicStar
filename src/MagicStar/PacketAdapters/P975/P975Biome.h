#pragma once

#include "MagicStar/PacketAdapters/P1001/P1001StartGameAdapter.h"
#include "MagicStar/PacketAdapters/P975/P975BlockProjection.h"
#include <vector>

namespace magicstar::packet_adapters {
enum class P975BiomeStatus { Converted, Invalid, Unsupported, CapacityExceeded };
inline constexpr std::size_t kP975BiomeBodyBudget = 8U * 1024U * 1024U;

namespace p975_biome {
// Local work budgets; neither is a protocol limit. Repeated entries and the
// resulting fixed-size/removal patches share a bounded parsing work budget.
struct Reader {
    struct Patch { std::size_t offset, length; std::string value; };
    std::vector<Patch> patches;
    detail::StartGameCursor cursor;
    std::uint32_t remaining = 262144;
    bool capacity = false;
    bool unsupported = false;
    explicit Reader(std::string_view bytes) : cursor(bytes) {}
    std::uint32_t count(std::size_t minimum) {
        auto n = cursor.count(cursor.var32(), minimum);
        if (n > remaining) { capacity = true; return 0; }
        remaining -= n;
        return n;
    }
    template <class F> void list(std::size_t minimum, F f) {
        auto n = count(minimum);
        for (std::uint32_t i = 0; i < n && cursor.valid() && !capacity; ++i) f();
    }
    template <class F> void optional(F f) { if (cursor.boolean()) f(); }
    void floats(unsigned n) { for (unsigned i = 0; i < n; ++i) cursor.finiteFloat(); }
    void weights() { list(6, [&] { cursor.skip(6); }); }
    void conditional() { weights(); cursor.skip(6); }
    void block() {
        auto offset = cursor.offset();
        auto source = cursor.little32();
        if (!cursor.valid()) return;
        auto target = ProjectP2225BlockNetworkIdToP975(source);
        if (!target) { unsupported = true; return; }
        if (*target == source) return;
        std::string bytes;
        for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<char>(*target >> shift));
        patches.push_back({offset, 4, std::move(bytes)});
    }
    void material() { for (unsigned i = 0; i < 5; ++i) block(); cursor.skip(4); }
    void coordinate() { cursor.var32(); cursor.skip(2); cursor.var32(); cursor.skip(10); cursor.var32(); }
    void feature() {
        list(15, [&] { coordinate(); });
        cursor.vars(2); cursor.skip(10); cursor.var32(); cursor.skip(2);
        cursor.skip(6); cursor.boolean();
    }
    void element() { floats(3); cursor.var32(); cursor.skip(2); cursor.var32(); cursor.skip(2); material(); }
    void capped() {
        list(4, [&] { block(); });
        list(4, [&] { block(); });
        for (unsigned i = 0; i < 3; ++i) optional([&] { block(); });
    }
    void noise() {
        list(4, [&] { block(); });
        list(17, [&] {
            auto start = cursor.offset();
            auto stringLength = cursor.var32(); cursor.skip(stringLength);
            bool defaults = stringLength == 0;
            for (unsigned i = 0; i < 3; ++i) {
                auto bits = cursor.little32();
                defaults = defaults && (bits & 0x7fffffffU) == 0;
                if ((bits & 0x7f800000U) == 0x7f800000U) unsupported = true;
            }
            unsupported = unsupported || !defaults;
            if (cursor.valid()) patches.push_back({start, cursor.offset() - start, {}});
            block();
        });
        cursor.string(); cursor.skip(4);
        list(4, [&] { floats(1); });
    }
    void builder() {
        optional([&] { material(); });
        cursor.booleans(4);
        optional([&] { block(); block(); cursor.booleans(2); });
        optional([&] { capped(); });
        optional([&] { noise(); });
    }
    void generation() {
        optional([&] { floats(4); });
        optional([&] { list(23, [&] { feature(); }); });
        optional([&] { block(); cursor.booleans(5); });
        optional([&] { list(42, [&] { element(); }); });
        optional([&] {
            for (unsigned i = 0; i < 4; ++i) weights();
            for (unsigned i = 0; i < 2; ++i) list(7, [&] { conditional(); });
            list(5, [&] { cursor.var32(); cursor.skip(4); });
        });
        optional([&] { floats(5); });
        optional([&] { list(7, [&] { conditional(); }); });
        optional([&] {
            list(17, [&] { cursor.skip(4); list(2, [&] { cursor.skip(2); }); floats(2); cursor.skip(4); });
        });
        optional([&] { cursor.byte(); });
        optional([&] { builder(); });
        optional([&] { builder(); });
    }
};
} // namespace p975_biome

[[nodiscard]] inline P975BiomeStatus ConvertP2225BiomeDefinitionListToP975(
    std::string_view body, std::string& output) {
    if (body.size() > kP975BiomeBodyBudget) return P975BiomeStatus::CapacityExceeded;
    p975_biome::Reader reader(body);
    auto& cursor = reader.cursor;
    reader.list(31, [&] {
        cursor.skip(4); reader.floats(5); cursor.skip(4); cursor.boolean();
        reader.optional([&] { reader.list(2, [&] { cursor.skip(2); }); });
        reader.optional([&] { reader.generation(); });
    });
    reader.list(1, [&] { cursor.string(); });
    if (reader.capacity) return P975BiomeStatus::CapacityExceeded;
    if (!cursor.finished()) return P975BiomeStatus::Invalid;
    // Cloudburst 7163a6a v975 is the target authority: two optional builders,
    // with block-only gradients. Its v1001 adds the source gradient expression
    // and range fields; only their default values have an evidenced projection.
    // Go 1.56.0 still has the older flat layout and is not a generation oracle.
    if (reader.unsupported) return P975BiomeStatus::Unsupported;
    std::string converted;
    converted.reserve(body.size());
    std::size_t start = 0;
    for (const auto& patch : reader.patches) {
        converted.append(body.substr(start, patch.offset - start));
        converted.append(patch.value);
        start = patch.offset + patch.length;
    }
    converted.append(body.substr(start));
    output.swap(converted);
    return P975BiomeStatus::Converted;
}
} // namespace magicstar::packet_adapters
