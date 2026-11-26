#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

class Level;

namespace magicstar::native {

struct NativeBlockRegistrySnapshot {
    struct StateKey {
        std::uint32_t networkId;
        std::uint32_t rawHash;
    };

    std::uint32_t blockTypes;
    int paletteType;
    std::string bytes;
    std::vector<StateKey> states;
};

struct NativeBlockRegistryFailure {
    char const* phase = "registry";
    std::uint32_t states = 0;
    std::string blockType;
    std::uint32_t networkId = 0;
    std::uint32_t canonicalHash = 0;
    std::uint32_t computedHash = 0;
    std::uint32_t cachedHash = 0;
};

[[nodiscard]] std::optional<NativeBlockRegistrySnapshot>
collectNativeBlockRegistry(Level& level, NativeBlockRegistryFailure& failure);

[[nodiscard]] bool publishNativeBlockRegistry(
    NativeBlockRegistrySnapshot const& snapshot, std::filesystem::path const& outputPath,
    NativeBlockRegistryFailure& failure
);

} // namespace magicstar::native
