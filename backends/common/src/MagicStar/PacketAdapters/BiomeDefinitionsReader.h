#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>

#include "MagicStar/Common/PacketCursor.h"

namespace magicstar::packet_adapters {

enum class BiomeDefinitionsReadStatus { Valid, Malformed, Unsupported, TooLarge };

inline constexpr std::size_t kBiomeDefinitionsBodyBudget = 64U * 1024U;

[[nodiscard]] inline BiomeDefinitionsReadStatus ValidateNameBoundBiomeDefinitions(std::string_view body) {
    using Status = BiomeDefinitionsReadStatus;
    if (body.size() > kBiomeDefinitionsBodyBudget) return Status::TooLarge;

    detail::PacketCursor cursor(body);
    constexpr std::size_t minimumBiomeBytes = 31;
    const auto biomeCount = cursor.count(cursor.var32(), minimumBiomeBytes);
    if (biomeCount == 0) return Status::Malformed;

    std::vector<std::uint16_t> biomeNameIndices;
    biomeNameIndices.reserve(biomeCount);
    std::uint16_t highestTagIndex = 0;
    for (std::uint32_t index = 0; index < biomeCount; ++index) {
        const auto nameIndex = cursor.little16();
        const auto biomeId = cursor.little16();
        for (unsigned field = 0; field < 5; ++field) cursor.finiteFloat();
        cursor.little32(); // Water colour.
        cursor.boolean(); // Rain.
        if (cursor.boolean()) {
            const auto tagCount = cursor.count(cursor.var32(), sizeof(std::uint16_t));
            for (std::uint32_t tag = 0; tag < tagCount; ++tag) {
                highestTagIndex = std::max(highestTagIndex, cursor.little16());
            }
        }
        const auto hasGeneration = cursor.boolean();
        if (!cursor.valid() || nameIndex > std::numeric_limits<std::int16_t>::max()) return Status::Malformed;
        // Generation data may reference backend block IDs. The shared catalog binds biomes by name.
        if (biomeId != std::numeric_limits<std::uint16_t>::max() || hasGeneration) return Status::Unsupported;
        biomeNameIndices.push_back(nameIndex);
    }

    const auto dictionaryCount = cursor.count(cursor.var32(), 1);
    if (highestTagIndex >= dictionaryCount) return Status::Malformed;

    std::vector<std::string_view> dictionary;
    dictionary.reserve(dictionaryCount);
    for (std::uint32_t index = 0; index < dictionaryCount && cursor.valid(); ++index) {
        dictionary.push_back(cursor.readString());
    }
    if (!cursor.finished()) return Status::Malformed;

    std::vector<std::string_view> biomeNames;
    biomeNames.reserve(biomeCount);
    for (const auto nameIndex : biomeNameIndices) {
        if (nameIndex >= dictionary.size()) return Status::Malformed;
        auto& name = dictionary[nameIndex];
        if (name.empty()) return Status::Malformed;
        biomeNames.push_back(name);
        // Reject repeated references without comparing the same dictionary string repeatedly.
        name = {};
    }
    std::sort(biomeNames.begin(), biomeNames.end());
    return std::adjacent_find(biomeNames.begin(), biomeNames.end()) == biomeNames.end()
               ? Status::Valid : Status::Malformed;
}

} // namespace magicstar::packet_adapters
