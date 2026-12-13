#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

namespace magicstar::packet_adapters {

struct BlockStateHashProperty {
    std::string_view name;
    std::variant<std::uint8_t, std::int32_t, std::string_view> value;
};

inline constexpr std::size_t kBlockStateHashBudget = 1024U * 1024U;
inline constexpr std::size_t kBlockStatePropertyBudget = 1024;

[[nodiscard]] inline std::optional<std::uint32_t> blockStateNbtHash(
    std::string_view name,
    std::span<BlockStateHashProperty const> properties
) {
    if (properties.size() > kBlockStatePropertyBudget) { return std::nullopt; }
    std::vector<BlockStateHashProperty> sorted(properties.begin(), properties.end());
    std::sort(sorted.begin(), sorted.end(), [](auto const& left, auto const& right) { return left.name < right.name; });
    std::uint32_t hash = 0x811c9dc5U;
    std::size_t bytes = 0;
    bool valid = true;
    auto byte = [&](std::uint8_t value) {
        if (bytes == kBlockStateHashBudget) { valid = false; return; }
        ++bytes;
        hash = (hash ^ value) * 0x01000193U;
    };
    auto fixed = [&](std::uint32_t value, unsigned width) {
        for (unsigned index = 0; index < width; ++index) { byte(static_cast<std::uint8_t>(value >> (index * 8))); }
    };
    auto text = [&](std::string_view value) {
        if (value.size() > 65535 || value.size() + 2 > kBlockStateHashBudget - bytes) {
            valid = false;
            return;
        }
        fixed(static_cast<std::uint32_t>(value.size()), 2);
        for (unsigned char valueByte : value) { byte(valueByte); }
    };
    byte(10); fixed(0, 2);
    byte(8); text("name"); text(name);
    byte(10); text("states");
    for (std::size_t index = 0; index < sorted.size() && valid; ++index) {
        auto const& property = sorted[index];
        if (index != 0 && property.name == sorted[index - 1].name) { return std::nullopt; }
        if (auto value = std::get_if<std::uint8_t>(&property.value)) {
            byte(1); text(property.name); byte(*value);
        } else if (auto value = std::get_if<std::int32_t>(&property.value)) {
            byte(3); text(property.name); fixed(static_cast<std::uint32_t>(*value), 4);
        } else if (auto value = std::get_if<std::string_view>(&property.value)) {
            byte(8); text(property.name); text(*value);
        } else { return std::nullopt; }
    }
    byte(0); byte(0);
    if (!valid) { return std::nullopt; }
    return hash;
}

[[nodiscard]] inline std::optional<std::uint32_t> blockStateNetworkHash(
    std::string_view name,
    std::span<BlockStateHashProperty const> properties
) {
    auto hash = blockStateNbtHash(name, properties);
    if (!hash) { return std::nullopt; }
    // The reserved network ID differs from unknown's raw serialization hash.
    return name == "minecraft:unknown" ? 0xfffffffeU : *hash;
}

} // namespace magicstar::packet_adapters
