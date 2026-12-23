#pragma once

#include "MagicStar/PacketAdapters/P120/P120Pre671SourceDirectories.h"
#include "MagicStar/PacketAdapters/P120/P630WorldDirectories.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ProjectP2225ActorDirectoryToP630(
    std::string_view nativeBody, std::string& target, detail::P120DirectorySha256 sha256) {
    if (!detail::IsPinnedP2225ActorDirectory(nativeBody, sha256)) return false;
    const auto body = P630ActorDirectoryBody();
    if (body.empty()) return false;
    target.assign(body);
    return true;
}

// After checking the actual no-generation wire body the native caller must
// also verify the live Level's numeric 630 biome identity intersection.
[[nodiscard]] inline P944BiomeStatus ProjectP2225ServerBiomesToP630(
    std::string_view nativeBody, std::string& target) {
    const auto status = detail::InspectP2225ServerGeneratedDirectory(nativeBody);
    if (status != P944BiomeStatus::Converted) return status;
    const auto body = P630BiomeDefinitionBody();
    if (body.empty()) return P944BiomeStatus::Malformed;
    target.assign(body);
    return P944BiomeStatus::Converted;
}

} // namespace magicstar::packet_adapters
