#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/P2168/P2168OptionalBootstrap.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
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

inline void ReadCameraFloats(PacketCursor& cursor, unsigned count) {
    for (unsigned index = 0; index < count; ++index) {
        cursor.finiteFloat();
    }
}

inline void ReadOptionalCameraFloats(PacketCursor& cursor, unsigned count) {
    if (cursor.boolean()) ReadCameraFloats(cursor, count);
}

inline void ReadOptionalCameraBool(PacketCursor& cursor) {
    if (cursor.boolean()) cursor.boolean();
}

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

inline void ReadCameraEaseName(PacketCursor& cursor) {
    static constexpr std::string_view names[] = {
        "linear", "spring",
        "in_quad", "out_quad", "in_out_quad",
        "in_cubic", "out_cubic", "in_out_cubic",
        "in_quart", "out_quart", "in_out_quart",
        "in_quint", "out_quint", "in_out_quint",
        "in_sine", "out_sine", "in_out_sine",
        "in_expo", "out_expo", "in_out_expo",
        "in_circ", "out_circ", "in_out_circ",
        "in_bounce", "out_bounce", "in_out_bounce",
        "in_back", "out_back", "in_out_back",
        "in_elastic", "out_elastic", "in_out_elastic",
    };
    const auto ease = cursor.readString();
    if (std::find(std::begin(names), std::end(names), ease) == std::end(names)) cursor.invalidate();
}

inline void ReadCameraSplineInstruction(PacketCursor& cursor) {
    cursor.finiteFloat(); // Total time
    if (cursor.byte() > 1) cursor.invalidate(); // Curve type
    const auto points = cursor.count(cursor.var32(), 12);
    for (std::uint32_t index = 0; index < points && cursor.valid(); ++index) {
        ReadCameraFloats(cursor, 3);
    }
    const auto progress_frames = cursor.count(cursor.var32(), 9);
    for (std::uint32_t index = 0; index < progress_frames && cursor.valid(); ++index) {
        ReadCameraFloats(cursor, 2);
        ReadCameraEaseName(cursor);
    }
    const auto rotation_frames = cursor.count(cursor.var32(), 17);
    for (std::uint32_t index = 0; index < rotation_frames && cursor.valid(); ++index) {
        ReadCameraFloats(cursor, 4);
        ReadCameraEaseName(cursor);
    }
    cursor.string(); // Spline identifier
    cursor.boolean(); // Load from JSON
}

inline void ReadP2193CameraInstruction(PacketCursor& cursor) {
    if (cursor.boolean()) { // Set
        cursor.little32(); // Preset index
        if (cursor.boolean()) {
            if (cursor.byte() >= 32) cursor.invalidate();
            cursor.finiteFloat();
        }
        for (const unsigned dimensions : {3, 2, 3, 2, 3}) {
            ReadOptionalCameraFloats(cursor, dimensions);
        }
        ReadOptionalCameraBool(cursor); // Default
        cursor.boolean(); // Ignore starting values
    }
    ReadOptionalCameraBool(cursor); // Clear
    if (cursor.boolean()) { // Fade
        ReadOptionalCameraFloats(cursor, 3); // Fade in, wait, fade out
        ReadOptionalCameraFloats(cursor, 3); // Native RGB uses three floats.
    }
    if (cursor.boolean()) { // Target
        ReadOptionalCameraFloats(cursor, 3);
        cursor.little64(); // Actor unique ID
    }
    ReadOptionalCameraBool(cursor); // Remove target
    if (cursor.boolean()) { // Field of view
        ReadCameraFloats(cursor, 2);
        ReadCameraEaseName(cursor);
        cursor.boolean(); // Clear field of view
    }
    if (cursor.boolean()) ReadCameraSplineInstruction(cursor);
    if (cursor.boolean()) cursor.little64(); // Attach to actor unique ID
    ReadOptionalCameraBool(cursor); // Detach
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
        detail::ReadP2193CameraInstruction(cursor);
        break;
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
        // The empty definition list is present in the 2193 join capture. The
        // SDKs disagree on the wire representation of a populated definition.
        return InspectP2168EmptyCameraSpline(body) == P2168OptionalBootstrapStatus::kValidated;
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
