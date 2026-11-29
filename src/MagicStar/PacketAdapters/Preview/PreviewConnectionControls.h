#pragma once

#include "MagicStar/PacketAdapters/Preview/PreviewWireModel.h"
#include "MagicStar/PacketAdapters/P2225/P2225Disconnect.h"
#include "MagicStar/PacketAdapters/P2225/P2225MovementRequests.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters::preview_control {

using preview_wire::BodyCheck;
using preview_wire::BodyDisposition;
using preview_wire::WireModel;

inline constexpr std::size_t kBodyBudget = 1024 * 1024;
inline constexpr std::int32_t kChangedPlayerAction = 38;

namespace implementation {

inline constexpr std::int32_t kLastP2225Reason = 150;
inline constexpr std::int32_t kLastPreviewReason = 159;

// Some values in the native client range have no shared archive declaration.
inline constexpr std::array kSharedClientActions{
    0, 1, 2, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18,
    21, 22, 23, 24, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 37
};

} // namespace implementation

[[nodiscard]] inline BodyCheck InspectDisconnect(
    std::string_view body, WireModel source, P2225DisconnectBody& result) {
    if (body.size() > kBodyBudget)
        return {BodyDisposition::CapacityExceeded, "connection control body exceeds the replay budget"};
    const auto parsed = ReadP2225DisconnectBody(body);
    if (!parsed) return {BodyDisposition::InvalidBody, "invalid Disconnect body"};
    const auto last = source == WireModel::P2225
        ? implementation::kLastP2225Reason : implementation::kLastPreviewReason;
    if (parsed->reason < 0 || parsed->reason > last)
        return {BodyDisposition::InvalidBody, "Disconnect reason is outside the source archive"};
    result = *parsed;
    return {};
}

[[nodiscard]] inline BodyCheck ProjectDisconnect(
    std::string_view body, WireModel source, WireModel target, std::string& output, P2225DisconnectBody& result) {
    P2225DisconnectBody parsed;
    const auto check = InspectDisconnect(body, source, parsed);
    if (!check) return check;
    if (target == WireModel::P2225 && parsed.reason > implementation::kLastP2225Reason)
        return {BodyDisposition::CannotRepresent, "Disconnect reason has no 2225 equivalent"};
    output = std::string(body);
    result = parsed;
    return {};
}

[[nodiscard]] inline BodyCheck InspectPlayerAction(std::string_view body, P2225PlayerActionBody& result) {
    if (body.size() > kBodyBudget)
        return {BodyDisposition::CapacityExceeded, "connection control body exceeds the replay budget"};
    const auto parsed = ReadP2225PlayerActionBody(body);
    if (!parsed) return {BodyDisposition::InvalidBody, "invalid PlayerAction body"};
    result = *parsed;
    return {};
}

[[nodiscard]] inline BodyCheck ProjectPlayerAction(
    std::string_view body, WireModel source, WireModel target, std::string& output, P2225PlayerActionBody& result) {
    P2225PlayerActionBody parsed;
    const auto check = InspectPlayerAction(body, parsed);
    if (!check) return check;
    const auto& shared = implementation::kSharedClientActions;
    if (source != target && !std::binary_search(shared.begin(), shared.end(), parsed.action))
        return {BodyDisposition::CannotRepresent, "PlayerAction is outside the shared documented client actions"};
    output = std::string(body);
    result = parsed;
    return {};
}

} // namespace magicstar::packet_adapters::preview_control
