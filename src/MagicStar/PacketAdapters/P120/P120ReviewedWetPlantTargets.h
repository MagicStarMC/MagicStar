#pragma once

#include <array>
#include <cstdint>

namespace magicstar::packet_adapters {

// Native stock 26.60.6 typed block-state hashes, for packet-wide proof.
// Sea grass keeps its TAG_String variant; lichen keeps its TAG_Int mask.
inline constexpr std::uint32_t kP2225ReviewedWetSingleSeagrassHash = 0x10617977U;
inline constexpr std::uint32_t kP2225ReviewedWetLowerSeagrassHash = 0xcea17144U;
inline constexpr std::uint32_t kP2225ReviewedWetUpperSeagrassHash = 0x1eed236eU;
inline constexpr std::uint32_t kP2225ReviewedWetLichenMask16Hash = 0xe536464dU;

struct P120AuditedWetPlantTarget {
    std::uint32_t protocol;
    bool stateHashes;
    std::uint32_t singleSeagrass;
    std::uint32_t lowerSeagrass;
    std::uint32_t upperSeagrass;
    std::uint32_t lichenMask16;
    bool sameVisualAndSelectionBoxes;
};

namespace detail {

// Independently verified stock BDS and Cloudburst per exact mode. The two
// 594 builds agree. The oldest two share collision, light and water support
// but not the three seagrass states' visual and selection boxes.
inline constexpr std::array<P120AuditedWetPlantTarget, 8> kP120AuditedWetPlantTargets{{
    {589U, false, 657U, 659U, 658U, 8803U, false},
    {594U, false, 658U, 660U, 659U, 8784U, false},
    {618U, true, 0x10617977U, 0xcea17144U, 0x1eed236eU, 0xe536464dU, true},
    {622U, true, 0x10617977U, 0xcea17144U, 0x1eed236eU, 0xe536464dU, true},
    {630U, true, 0x10617977U, 0xcea17144U, 0x1eed236eU, 0xe536464dU, true},
    {649U, false, 674U, 676U, 675U, 9452U, true},
    {662U, true, 0x10617977U, 0xcea17144U, 0x1eed236eU, 0xe536464dU, true},
    {671U, true, 0x10617977U, 0xcea17144U, 0x1eed236eU, 0xe536464dU, true},
}};

} // namespace detail

// Evidence only; don't use this lookup to select a runtime path.
[[nodiscard]] constexpr const P120AuditedWetPlantTarget* GetP120AuditedWetPlantTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    for (const auto& entry : detail::kP120AuditedWetPlantTargets)
        if (entry.protocol == protocol && entry.stateHashes == targetStateHashes) return &entry;
    return nullptr;
}

// Data lookup for the six exact profiles, not an authorization to send.
// The caller still verifies the whole native #174, second-storage source
// water at each paired cell, both original halves of tall seagrass, and
// protected read-only delivery. No water, plant, or height is synthesized.
[[nodiscard]] constexpr const P120AuditedWetPlantTarget* GetP120ReviewedWetPlantTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    const auto* entry = GetP120AuditedWetPlantTarget(protocol, targetStateHashes);
    return entry && entry->sameVisualAndSelectionBoxes ? entry : nullptr;
}

[[nodiscard]] constexpr bool HasP120ReviewedWetPlantTarget(
    std::uint32_t protocol, bool targetStateHashes) {
    return GetP120ReviewedWetPlantTarget(protocol, targetStateHashes) != nullptr;
}

} // namespace magicstar::packet_adapters
