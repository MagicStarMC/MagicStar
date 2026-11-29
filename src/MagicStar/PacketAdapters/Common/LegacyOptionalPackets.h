#pragma once

#include "MagicStar/Common/PacketCursor.h"

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool IsLegacySourceOnlyRequest(std::uint32_t id) {
    return id == 354 || id == 356 || id == 357 || id == 358 || id == 360;
}

[[nodiscard]] constexpr bool IsLegacySourceOnlyNotification(std::uint32_t id) {
    return id == 353 || id == 355 || id == 357 || id == 359;
}

[[nodiscard]] constexpr bool IsLegacyOptionalRequest(std::uint32_t id) {
    return id == 27 || id == 177 || id == 190 || id == 194;
}

[[nodiscard]] inline bool ValidateLegacyEditorNetwork(std::string_view body) {
    if (body.size() > 1024 * 1024) return false;
    detail::PacketCursor cursor(body);
    cursor.boolean();
    const auto variant = cursor.readString();
    cursor.string(); // BDS owns interpretation of the opaque variant data.
    return cursor.finished() && !variant.empty() && variant.size() <= 256;
}

[[nodiscard]] inline bool ConvertEarlyActorJumpRequest(
    std::string_view body, std::string& output, std::uint64_t playerRuntime) {
    detail::PacketCursor cursor(body);
    const auto target = cursor.var64();
    const auto event = cursor.byte();
    const auto data = cursor.signed32();
    if (!cursor.finished() || !playerRuntime || target != playerRuntime || event != 1 || data != 0)
        return false;
    std::string(body).append(1, '\0').swap(output);
    return true;
}

[[nodiscard]] inline bool ValidateLegacyOptionalRequest(
    std::uint32_t id, std::string_view body, std::uint64_t playerRuntime) {
    if (playerRuntime == 0) return false;
    detail::PacketCursor cursor(body);
    switch (id) {
    case 27: {
        const auto target = cursor.var64();
        const auto event = cursor.byte();
        const auto data = cursor.signed32();
        const auto hasPosition = cursor.boolean();
        // The shared enum includes server-owned events. Only a plain self Jump is admitted.
        return cursor.finished() && target == playerRuntime && event == 1 && data == 0 && !hasPosition;
    }
    case 177: {
        if (body.size() > 1024 * 1024) return false;
        const auto channel = cursor.readString();
        cursor.string();
        return cursor.finished() && !channel.empty() && channel.size() <= 256;
    }
    case 190:
        return ValidateLegacyEditorNetwork(body);
    case 194: {
        const auto batch = cursor.signed32();
        const auto repeats = cursor.signed32();
        const auto rotation = cursor.byte();
        cursor.boolean();
        cursor.vars(3); // Signed XYZ; only the framing needs validation here.
        const auto perRow = cursor.signed32();
        const auto test = cursor.readString();
        // The plugin does not execute tests or decide who can run them.
        return cursor.finished() && batch >= 0 && repeats >= 0 && perRow >= 0 &&
               rotation <= 3 && !test.empty() && test.size() <= 256;
    }
    default:
        return false;
    }
}

} // namespace magicstar::packet_adapters
