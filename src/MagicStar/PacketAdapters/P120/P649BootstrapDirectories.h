#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P120/P120Pre671SourceDirectories.h"
#include "MagicStar/PacketAdapters/P120/P649ActorDirectory.h"
#include "MagicStar/PacketAdapters/P120/P649BiomeDefinitions.h"
#include "MagicStar/PacketAdapters/P944/P944Biome.h"

namespace magicstar::packet_adapters {

using P649DirectorySha256 = detail::P120DirectorySha256;

// Exact stock 26.60.6 BDS #119 source body; no guesses for added, removed,
// reordered, or conflicting modern records. Target entries are independently
// pinned 649 data and never come from a modified modern packet.
[[nodiscard]] inline bool ProjectP2225ActorDirectoryToP649(
    std::string_view nativeBody, std::string& target, P649DirectorySha256 sha256) {
    if (!detail::IsPinnedP2225ActorDirectory(nativeBody, sha256)) return false;
    const auto oldDirectory = P649ActorDirectoryBody();
    if (oldDirectory.empty()) return false;
    target.assign(oldDirectory);
    return true;
}

// The caller must separately verify the authoritative Level registry against
// the 649 numeric names and IDs. This preserves the native no-generation gate;
// the modern wire shape and the old visible climate directory are not reused.
[[nodiscard]] inline P944BiomeStatus ProjectP2225ServerBiomesToP649(
    std::string_view nativeBody, std::string& target) {
    const auto status = detail::InspectP2225ServerGeneratedDirectory(nativeBody);
    if (status != P944BiomeStatus::Converted) return status;
    const auto oldDefinitions = P649BiomeDefinitionBody();
    if (oldDefinitions.empty()) return P944BiomeStatus::Malformed;
    target.assign(oldDefinitions);
    return P944BiomeStatus::Converted;
}

} // namespace magicstar::packet_adapters
