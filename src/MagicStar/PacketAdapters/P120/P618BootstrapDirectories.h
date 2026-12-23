#pragma once

#include "MagicStar/PacketAdapters/P120/P120Pre671SourceDirectories.h"
#include "MagicStar/PacketAdapters/P120/P618BootstrapData.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ProjectP2225ActorDirectoryToP618(
    std::string_view nativeBody, std::string& target, detail::P120DirectorySha256 sha256) {
    if (!detail::IsPinnedP2225ActorDirectory(nativeBody, sha256)) return false;
    const auto body = P618ActorDirectoryBody();
    if (body.empty()) return false;
    target.assign(body);
    return true;
}

// A current server-generated 2225 directory is still required, independently
// of the established 618 target shape. Verify the live numeric IDs separately.
[[nodiscard]] inline P944BiomeStatus ProjectP2225ServerBiomesToP618(
    std::string_view nativeBody, std::string& target) {
    const auto status = detail::InspectP2225ServerGeneratedDirectory(nativeBody);
    if (status != P944BiomeStatus::Converted) return status;
    const auto body = P618BiomeDefinitionBody();
    if (body.empty()) return P944BiomeStatus::Malformed;
    target.assign(body);
    return P944BiomeStatus::Converted;
}

} // namespace magicstar::packet_adapters
