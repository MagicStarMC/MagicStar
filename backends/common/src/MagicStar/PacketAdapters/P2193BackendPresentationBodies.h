#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/P2193Camera.h"
#include "MagicStar/PacketAdapters/P2193ItemRegistryToP2225.h"

namespace magicstar::packet_adapters {
namespace detail {

inline constexpr std::size_t kP2193BackendCameraBodyBudget = 1024 * 1024;
inline constexpr std::size_t kP2193BackendTrimDataBodyBudget = 8 * 1024 * 1024;

}  // namespace detail

[[nodiscard]] inline bool ValidateP2193BackendPresentationEgressBody(
    std::uint32_t id, std::string_view body) {
    switch (id) {
    case 198:  // CameraPresets.
    case 320:  // CameraAimAssistPresets.
    case 338:  // CameraSpline. The shared validator only admits the empty list.
        return body.size() <= detail::kP2193BackendCameraBodyBudget && ValidateP2193CameraNotification(id, body);
    default:
        return false;
    }
}

// The caller must have published the matching projected registry before sending this body.
[[nodiscard]] inline bool ValidateP2193BackendTrimDataEgressBody(
    std::string_view body, const P2193ToP2225ItemBinding& binding) {
    if (body.size() > detail::kP2193BackendTrimDataBodyBudget) return false;
    detail::PacketCursor cursor(body);
    const auto patterns = cursor.count(cursor.var32(), 2);
    for (std::uint32_t index = 0; index < patterns; ++index) {
        const auto item = cursor.readString();
        if (cursor.readString().empty() || !binding.FindBackendItemId(item)) return false;
    }
    const auto materials = cursor.count(cursor.var32(), 3);
    for (std::uint32_t index = 0; index < materials; ++index) {
        const auto material = cursor.readString();
        cursor.string();  // Presentation color.
        if (material.empty() || !binding.FindBackendItemId(cursor.readString())) return false;
    }
    return cursor.finished();
}

}  // namespace magicstar::packet_adapters
