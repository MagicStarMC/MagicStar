#pragma once

#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Translation/World.h"

#include <filesystem>
#include <fstream>

namespace magicstar::native {

inline std::shared_ptr<const translation::Definitions> loadDefinitions(
    const std::filesystem::path& configDir, const std::filesystem::path& modDir
) {
    // Respect each existing local override independently. Corrupt overrides
    // must fail the same size and digest checks as the packaged tables.
    const auto source = [&](const char* name) {
        const auto local = configDir / name;
        std::error_code error;
        if (std::filesystem::exists(local, error) || error) return local;
        return modDir / "data" / name;
    };
    const auto path = source("start-game.definitions");
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream || stream.tellg() != 72860) return {};
    std::string encoded(72860, '\0');
    stream.seekg(0);
    if (!stream.read(encoded.data(), encoded.size()) ||
        Sha256Lowercase(encoded) != "1e7e585257e8f57e4bf29f8c84f8b43683b007772ace91355302f0a22897d247") return {};
    const auto legacy = source("legacy-item-components.bin");
    std::error_code error;
    if (!std::filesystem::exists(legacy, error)) {
        if (error) return {};
        return translation::readDefinitions(encoded);
    }
    std::ifstream catalog(legacy, std::ios::binary | std::ios::ate);
    if (!catalog || catalog.tellg() != 180529) return {};
    std::string components(180529, '\0');
    catalog.seekg(0);
    if (!catalog.read(components.data(), components.size()) ||
        Sha256Lowercase(components) != "8b7ab33ffb739b705b0590a83bb9e8f892c13066ac1497f4b95f944300ac0539") return {};
    return translation::readDefinitions(encoded, components);
}
} // namespace magicstar::native
