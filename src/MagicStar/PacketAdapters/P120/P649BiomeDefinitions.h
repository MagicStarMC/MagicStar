#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/Data/P649WorldDirectoriesData.h"
#include "MagicStar/PacketAdapters/P120/P671BiomeDefinitions.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP649BiomeDefinitionListPacketId = 122;

namespace detail {

[[nodiscard]] consteval std::uint64_t P649BiomeBaseFingerprint() {
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    const auto number = [&](std::uint32_t value) { hash = (hash ^ value) * 0x100000001b3ULL; };
    const auto text = [&](std::string_view value) {
        for (const auto byte : value) number(static_cast<unsigned char>(byte));
        number(0);
    };
    for (const auto& key : kP671BiomeFloatKeys) text(key);
    for (const auto& row : kP671BiomeFacts) {
        text(row.name);
        number(row.id);
        number(row.rain);
        for (const auto bits : row.float_bits) number(bits);
        number(row.tag_count);
        for (std::size_t index = 0; index < row.tag_count; ++index)
            text(kP671BiomeTags[kP671BiomeTagIndexes[row.tag_offset + index]]);
    }
    return hash;
}

static_assert(kP671BiomeFacts.size() == kP649BiomeCount && P649BiomeBaseFingerprint() == kP649ReviewedBiomeBaseFingerprint);
static_assert(std::is_sorted(kP671BiomeTags.begin(), kP671BiomeTags.end()));

} // namespace detail

[[nodiscard]] constexpr std::optional<std::uint16_t> FindP649BiomeId(std::string_view name) noexcept {
    return FindP671BiomeId(name); // The independently verified numeric biome palettes agree.
}

// The pinned PocketMine 649 server-generated climate body, not the extended
// Cloudburst position-generation definitions or an unmodified 662/671 body.
[[nodiscard]] inline std::string_view P649BiomeDefinitionBody() {
    static const std::string definitions = [] {
        std::string body("\x0a\0", 2);
        body.reserve(detail::kP649BiomeBodySize);
        const auto text = [&](std::string_view value) {
            wire::appendVarUInt32(body, static_cast<std::uint32_t>(value.size()));
            body.append(value);
        };
        const auto tag = [&](char type, std::string_view key) { body.push_back(type); text(key); };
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
            body.push_back('\x08');
            wire::appendVarUInt32(body, static_cast<std::uint32_t>(biome.tag_count) << 1);
            std::array<std::uint8_t, detail::kP671BiomeTags.size()> tag_indexes{};
            if (biome.tag_count > tag_indexes.size()) return std::string{};
            std::copy_n(detail::kP671BiomeTagIndexes.begin() + biome.tag_offset,
                        biome.tag_count, tag_indexes.begin());
            const auto end = tag_indexes.begin() + biome.tag_count;
            std::sort(tag_indexes.begin(), end);
            for (auto index = tag_indexes.begin(); index != end; ++index) text(detail::kP671BiomeTags[*index]);
            for (std::size_t index = 6; index < biome.float_bits.size(); ++index) write_float(index);
            body.push_back('\0');
        }
        body.push_back('\0');
        if (body.size() != detail::kP649BiomeBodySize) return std::string{};
        return body;
    }();
    return definitions;
}

} // namespace magicstar::packet_adapters
