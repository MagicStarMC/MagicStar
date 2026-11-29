#pragma once

#include "MagicStar/PacketAdapters/P2168/P2168PlayerRequests.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool IsP2193EducationRequest(std::uint32_t id) {
    switch (id) {
    case 109: // LabTable StartCombine
    case 171: // CreatePhoto
    case 178: // CodeBuilderSource
        return true;
    default:
        return false;
    }
}

[[nodiscard]] inline bool ValidateP2193EducationRequest(std::uint32_t id, std::string_view body) {
    // Native handlers authorize these operations and resolve their targets.
    return IsP2193EducationRequest(id) && ValidateP2168PlayerRequest(id, body, 0);
}

[[nodiscard]] constexpr bool IsP2193EducationNotification(std::uint32_t id) {
    switch (id) {
    case 89:  // AddBehaviorTree
    case 95:  // AutomationClientConnect
    case 99:  // PhotoTransfer
    case 109: // LabTable
    case 137: // EducationSettings with the shared option shape
    case 150: // CodeBuilder
    case 195: // GameTestResults
    case 304: // AgentAnimation
        return true;
    default:
        return false;
    }
}

[[nodiscard]] inline bool ValidateP2193EducationNotification(std::uint32_t id, std::string_view body) {
    detail::P2225InventoryCursor cursor(body);
    switch (id) {
    case 89: // AddBehaviorTree
    case 95: // AutomationClientConnect
        cursor.slice();
        break;
    case 99: { // PhotoTransfer
        constexpr std::uint8_t kLastPhotoType = 2;
        cursor.slice(); // Photo name.
        cursor.slice(); // Image bytes stay opaque.
        cursor.slice(); // Book ID.
        const auto photoType = cursor.byte();
        const auto sourceType = cursor.byte();
        if (photoType > kLastPhotoType || sourceType > kLastPhotoType) return false;
        cursor.take(8); // Owner unique ID.
        cursor.slice(); // New photo name.
        break;
    }
    case 109: { // LabTable
        constexpr std::uint8_t kReset = 2;
        constexpr std::uint8_t kLastLabReaction = 12;
        if (cursor.byte() > kReset) return false;
        cursor.signed32();
        cursor.signed32();
        cursor.signed32();
        if (cursor.byte() > kLastLabReaction) return false;
        break;
    }
    case 137: // EducationSettings
        cursor.slice(); // Code Builder URI.
        cursor.slice(); // Code Builder title.
        cursor.boolean();
        cursor.boolean();
        cursor.slice(); // Post-process filter.
        cursor.slice(); // Screenshot border.
        // Reference readers disagree about the present payloads for these options.
        if (cursor.boolean()) return false; // Agent capabilities.
        if (cursor.boolean()) cursor.slice(); // Override URI.
        cursor.boolean(); // Quiz.
        if (cursor.boolean()) return false; // External link settings.
        break;
    case 150: // CodeBuilder
        cursor.slice();
        cursor.boolean();
        break;
    case 195: // GameTestResults
        cursor.boolean();
        cursor.slice();
        cursor.slice();
        break;
    case 304: { // AgentAnimation
        constexpr std::uint8_t kShrug = 1;
        if (cursor.byte() > kShrug) return false;
        std::size_t runtimeOffset = cursor.offset();
        return cursor.valid() && wire::readVarUInt<std::uint64_t>(body, runtimeOffset) && runtimeOffset == body.size();
    }
    default:
        return false;
    }
    return cursor.finished();
}

} // namespace magicstar::packet_adapters
