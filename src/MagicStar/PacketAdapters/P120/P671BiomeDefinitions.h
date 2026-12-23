#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P120/Data/P671BiomeDefinitionsData.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP671BiomeDefinitionListPacketId = 122;

// Numeric IDs belong to chunk biome palettes, not the NBT definition body.
[[nodiscard]] constexpr std::optional<std::uint16_t> FindP671BiomeId(
    std::string_view name) noexcept {
    const auto& rows = detail::kP671BiomeFacts;
    const auto row = std::lower_bound(rows.begin(), rows.end(), name,
        [](const auto& biome, auto key) { return biome.name < key; });
    return row != rows.end() && row->name == name
        ? std::optional{row->id} : std::nullopt;
}

// The live 26.60.6 registry can contain an unnamed entry at 50 in
// addition to the 89 named biomes. It is never a legal 671 palette ID.
class P671NativeBiomeCheck {
    std::array<bool, 196> seen{};
    std::size_t named = 0;

public:
    [[nodiscard]] bool accept(std::string_view name, std::uint32_t id, decltype(&FindP671BiomeId) lookup = FindP671BiomeId) {
        if (id >= seen.size() || seen[id]) return false;
        if (id == 50) {
            if (!name.empty()) return false;
        } else {
            if (name.starts_with("minecraft:")) name.remove_prefix(10);
            if (lookup(name) != id &&
                !(id == 193 && name == "pale_garden") &&
                !(id == 194 && name == "sulfur_caves") &&
                !(id == 195 && name == "dappled_forest")) return false;
            ++named;
        }
        seen[id] = true;
        return true;
    }

    [[nodiscard]] bool complete() const { return named == detail::kP671BiomeFacts.size() + 3; }
};

// Exact reference for a vanilla server-generated 671 world. The caller must
// confirm that profile, select the session, and add the packet framing.
[[nodiscard]] inline std::string_view P671BiomeDefinitionBody() {
    static const std::string definitions = [] {
        std::string body("\x0a\0", 2);
        body.reserve(detail::kP671BiomeBodySize);
        const auto text = [&body](std::string_view value) {
            wire::appendVarUInt32(body, static_cast<std::uint32_t>(value.size()));
            body.append(value);
        };
        const auto tag = [&body, &text](char type, std::string_view key) {
            body.push_back(type);
            text(key);
        };
        for (const auto& biome : detail::kP671BiomeFacts) {
            tag('\x0a', biome.name);
            const auto write_float = [&](std::size_t index) {
                tag('\x05', detail::kP671BiomeFloatKeys[index]);
                for (unsigned shift = 0; shift < 32; shift += 8)
                    body.push_back(static_cast<char>(biome.float_bits[index] >> shift));
            };
            for (std::size_t index = 0; index < 5; ++index) write_float(index);
            tag('\x08', "name_hash");
            text(biome.name);
            tag('\x01', "rain");
            body.push_back(static_cast<char>(biome.rain));
            write_float(5); // red_spores
            tag('\x09', "tags");
            body.push_back('\x08'); // List of strings, with zigzag count.
            wire::appendVarUInt32(body, static_cast<std::uint32_t>(biome.tag_count) << 1);
            for (std::size_t index = 0; index < biome.tag_count; ++index) {
                const auto code = detail::kP671BiomeTagIndexes[biome.tag_offset + index];
                text(detail::kP671BiomeTags[code]);
            }
            for (std::size_t index = 6; index < biome.float_bits.size(); ++index) write_float(index);
            body.push_back('\0');
        }
        body.push_back('\0');
        return body;
    }();
    return definitions;
}

}  // namespace magicstar::packet_adapters
