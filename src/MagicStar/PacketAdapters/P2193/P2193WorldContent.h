#pragma once

#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"
#include "MagicStar/PacketAdapters/P2193/P2193BlockProjection.h"
#include "MagicStar/PacketAdapters/P2225/P2225LegacyLevelEvent.h"
#include "MagicStar/PacketAdapters/P2225/P2225MapReader.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ValidateP2193BlockActorData(std::string_view body) {
    constexpr std::size_t kBodyBudget = 8U * 1024U * 1024U;
    if (body.size() > kBodyBudget) return false;
    detail::PacketCursor cursor(body);
    cursor.vars(3); // Block position
    // The pinned native block actor codec rejects tag 12, including list elements.
    return detail::ReadNetworkNbtCompound<11>(cursor) && cursor.finished();
}

[[nodiscard]] inline bool ValidateP2193Map(std::string_view body) {
    return detail::ReadP2225Map(
        body,
        [](std::uint32_t type, bool entity, bool block) {
            return entity == (type == 0) && block == (type == 1);
        },
        [](std::uint8_t, std::size_t) {}
    ) == detail::P2225MapReadStatus::Valid;
}

[[nodiscard]] constexpr bool IsP2193WorldContentNotification(std::uint32_t id) {
    return id == 25 || id == 56 || id == 67 || id == 124 || id == 314;
}

[[nodiscard]] constexpr bool IsP2193WorldEditRequest(std::uint32_t id) {
    switch (id) {
    case 78:  // CommandBlockUpdate
    case 90:  // StructureBlockUpdate
    case 97:  // BookEdit
    case 98:  // NpcRequest
    case 125: // LecternUpdate
    case 131: // MapCreateLockedCopy
    case 132: // StructureTemplateDataRequest
        return true;
    default:
        return false;
    }
}

[[nodiscard]] inline bool PrepareP2193WorldContentNotification(std::uint32_t id, std::string& body) {
    switch (id) {
    case 25: {
        std::string target;
        const auto status = detail::ConvertP2225LevelEventBody<ProjectP2225BlockNetworkIdToP2193>(body, target);
        if (status != LegacyLevelEventStatus::kValidated) return false;
        body.swap(target);
        return true;
    }
    case 56:
        return ValidateP2193BlockActorData(body);
    case 67:
        return ValidateP2193Map(body);
    case 124:
        return InspectP2225LegacyLevelEventGeneric(body) == LegacyLevelEventStatus::kValidated;
    case 314: {
        detail::PacketCursor cursor(body);
        cursor.string(); // Structure feature name
        return cursor.finished();
    }
    default:
        return false;
    }
}

} // namespace magicstar::packet_adapters
