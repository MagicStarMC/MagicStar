#pragma once

#include "MagicStar/PacketAdapters/P120/P120Pre671SourceDirectories.h"
#include "MagicStar/PacketAdapters/P120/P622WorldDirectories.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ProjectP2225ActorDirectoryToP622(
    std::string_view nativeBody, std::string& target, detail::P120DirectorySha256 sha256) {
    if (!detail::IsPinnedP2225ActorDirectory(nativeBody, sha256)) return false;
    const auto body = P622ActorDirectoryBody();
    if (body.empty()) return false;
    target.assign(body);
    return true;
}

// The live Level's 622 numeric palette must also match at the native call site.
// Generation-bearing modern directories never silently become old templates.
[[nodiscard]] inline P944BiomeStatus ProjectP2225ServerBiomesToP622(
    std::string_view nativeBody, std::string& target) {
    const auto status = detail::InspectP2225ServerGeneratedDirectory(nativeBody);
    if (status != P944BiomeStatus::Converted) return status;
    const auto body = P622BiomeDefinitionBody();
    if (body.empty()) return P944BiomeStatus::Malformed;
    target.assign(body);
    return P944BiomeStatus::Converted;
}

} // namespace magicstar::packet_adapters
