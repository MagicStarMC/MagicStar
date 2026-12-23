#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P944/P944Biome.h"

namespace magicstar::packet_adapters::detail {

using P120DirectorySha256 = std::optional<std::string> (*)(std::string_view);

[[nodiscard]] inline bool IsPinnedP2225ActorDirectory(std::string_view body, P120DirectorySha256 sha256) {
    constexpr std::string_view sourceSha =
        "b51bb887d20b8e4b1dd7537673cd0ea87087d0c886dcde1a0d2a133d02e49b15";
    return body.size() == 8971 && sha256 && sha256(body) == sourceSha;
}

// Validate the actual modern input only. Target NBT, target palette, and
// current native Level comparisons are the individual version's concern.
[[nodiscard]] inline P944BiomeStatus InspectP2225ServerGeneratedDirectory(std::string_view body) {
    if (body.size() > kP944BiomeBodyBudget) return P944BiomeStatus::TooLarge;
    P2225InventoryCursor header(body);
    const auto count = header.var32();
    if (!header.valid() || count != 89) return P944BiomeStatus::Malformed;
    std::string checked;
    return ConvertP2225ServerBiomesToP944(body, checked);
}

} // namespace magicstar::packet_adapters::detail
