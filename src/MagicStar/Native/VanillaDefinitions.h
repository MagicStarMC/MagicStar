#pragma once

#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/Translation/World.h"

#include <filesystem>
#include <fstream>

namespace magicstar::native {

inline std::shared_ptr<const translation::Definitions> loadDefinitions(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream || stream.tellg() != 72860) return {};
    std::string encoded(72860, '\0');
    stream.seekg(0);
    if (!stream.read(encoded.data(), encoded.size()) ||
        Sha256Lowercase(encoded) != "1e7e585257e8f57e4bf29f8c84f8b43683b007772ace91355302f0a22897d247") return {};
    return translation::readDefinitions(encoded);
}
} // namespace magicstar::native
