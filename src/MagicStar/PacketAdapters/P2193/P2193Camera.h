#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/P2168/P2168OptionalBootstrap.h"
#include "MagicStar/PacketAdapters/P2225/P2225CameraMotion.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool IsP2193CameraNotification(std::uint32_t id) {
    switch (id) {
    case 73:  // Education tripod camera
    case 198: // CameraPresets
    case 300: // CameraInstruction
    case 316: // CameraAimAssist
    case 320: // CameraAimAssistPresets
    case 338: // CameraSpline
    case 339: // CameraAimAssistActorPriority
        return true;
    default:
        return false;
    }
}

[[nodiscard]] constexpr bool IsP2193CameraRequest(std::uint32_t id) {
    return id == 321; // ClientCameraAimAssist
}

[[nodiscard]] inline bool ValidateP2193CameraRequest(std::string_view frame) {
    BootstrapControlFrame control;
    return InspectBootstrapControlFrame(frame, control) == BootstrapControlStatus::kValidated &&
           IsP2193CameraRequest(control.header);
}

namespace detail {

inline void ReadOptionalCameraString(PacketCursor& cursor) {
    if (cursor.boolean()) cursor.string();
}

inline void ReadOptionalCameraEnum(PacketCursor& cursor, unsigned maximum) {
    if (cursor.boolean() && cursor.byte() > maximum) cursor.invalidate();
}

inline void ReadP2193CameraPresets(PacketCursor& cursor) {
    const auto count = cursor.count(cursor.var32(), 24);
    for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
        cursor.string(); // Name
        cursor.string(); // Parent
        for (unsigned field = 0; field < 6; ++field) ReadOptionalCameraFloats(cursor, 1);
        ReadOptionalCameraBool(cursor); // Snap to target
        ReadOptionalCameraFloats(cursor, 2); // Horizontal limit
        ReadOptionalCameraFloats(cursor, 2); // Vertical limit
        ReadOptionalCameraBool(cursor); // Continue targeting
        ReadOptionalCameraFloats(cursor, 1); // Block listening radius
        ReadOptionalCameraFloats(cursor, 2); // View offset
        ReadOptionalCameraFloats(cursor, 3); // Entity offset
        for (unsigned field = 0; field < 3; ++field) ReadOptionalCameraFloats(cursor, 1);
        ReadOptionalCameraEnum(cursor, 1); // Listener
        ReadOptionalCameraBool(cursor); // Player effects
        if (cursor.boolean()) {
            ReadOptionalCameraString(cursor); // Aim assist preset name
            ReadOptionalCameraEnum(cursor, 1); // Native target mode is one byte.
            ReadOptionalCameraFloats(cursor, 2);
            ReadOptionalCameraFloats(cursor, 1);
        }
        ReadOptionalCameraEnum(cursor, 4); // Control scheme
        cursor.boolean(); // Inherited starting rotation
        ReadOptionalCameraFloats(cursor, 2); // Starting rotation
    }
}

inline void ReadCameraAimAssistPriorities(PacketCursor& cursor) {
    const auto count = cursor.count(cursor.var32(), 5);
    for (std::uint32_t index = 0; index < count && cursor.valid(); ++index) {
        cursor.string();
        cursor.little32(); // Signed priority
    }
}

inline void ReadP2193CameraAimAssistPresets(PacketCursor& cursor) {
    const auto categories = cursor.count(cursor.var32(), 7);
    for (std::uint32_t index = 0; index < categories && cursor.valid(); ++index) {
        cursor.string();
        // Entity, block, block tag and entity family priority lists.
        for (unsigned list = 0; list < 4; ++list) ReadCameraAimAssistPriorities(cursor);
        if (cursor.boolean()) cursor.little32(); // Default entity priority
        if (cursor.boolean()) cursor.little32(); // Default block priority
    }
    const auto presets = cursor.count(cursor.var32(), 9);
    for (std::uint32_t index = 0; index < presets && cursor.valid(); ++index) {
        cursor.string();
        // Block, entity, tag, family and liquid lists contain names.
        for (unsigned list = 0; list < 5; ++list) {
            const auto names = cursor.count(cursor.var32(), 1);
            for (std::uint32_t name = 0; name < names && cursor.valid(); ++name) cursor.string();
        }
        const auto items = cursor.count(cursor.var32(), 2);
        for (std::uint32_t item = 0; item < items && cursor.valid(); ++item) {
            cursor.string();
            cursor.string();
        }
        ReadOptionalCameraString(cursor); // Default item category
        ReadOptionalCameraString(cursor); // Hand category
    }
    if (cursor.byte() > 1) cursor.invalidate(); // Set or add to existing
}

} // namespace detail

// Forward the exact body after validation. The camera definitions and
// instructions share server-assigned preset indices and entity handles.
[[nodiscard]] inline bool ValidateP2193CameraNotification(std::uint32_t id, std::string_view body) {
    detail::PacketCursor cursor(body);
    switch (id) {
    case 73:
        cursor.var64(); // Camera actor unique ID
        cursor.var64(); // Target player unique ID
        break;
    case 198:
        detail::ReadP2193CameraPresets(cursor);
        break;
    case 300:
        return ValidateP2225CameraInstruction(body);
    case 316: {
        cursor.string();
        detail::ReadCameraFloats(cursor, 3);
        const auto target_mode = cursor.byte();
        const auto action = cursor.byte();
        cursor.boolean(); // Debug rendering
        return cursor.finished() && target_mode <= 1 && action <= 1;
    }
    case 320:
        detail::ReadP2193CameraAimAssistPresets(cursor);
        break;
    case 338:
        return InspectP2168CameraSpline(body) == P2168OptionalBootstrapStatus::kValidated;
    case 339: {
        const auto count = cursor.count(cursor.var32(), 16);
        // Each row carries four little-endian int32 fields, including the actor index.
        cursor.skip(static_cast<std::size_t>(count) * 16);
        break;
    }
    default:
        return false;
    }
    return cursor.finished();
}

} // namespace magicstar::packet_adapters
