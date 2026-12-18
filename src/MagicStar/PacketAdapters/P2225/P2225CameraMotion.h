#pragma once

#include "MagicStar/Common/PacketCursor.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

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

inline std::string_view ReadCameraEaseName(PacketCursor& cursor) {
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
    return ease;
}

inline void ReadCameraControlPoints(PacketCursor& cursor) {
    const auto points = cursor.count(cursor.var32(), 12);
    for (std::uint32_t index = 0; index < points && cursor.valid(); ++index) {
        ReadCameraFloats(cursor, 3);
    }
}

inline bool IsCameraSplineName(std::string_view name) {
    const auto word = [](std::string_view text) {
        return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
        });
    };
    const auto split = name.find(':');
    return split != name.npos && word(name.substr(0, split)) && word(name.substr(split + 1));
}

// Definitions (#338) use a string type and optional easing. Inline instructions
// (#300) use a byte type and a required easing name for every key frame.
inline void ReadCameraSplineDefinition(PacketCursor& cursor) {
    if (!IsCameraSplineName(cursor.readString()) || cursor.finiteFloat() < 0) {
        cursor.invalidate();
        return;
    }
    const auto type = cursor.readString();
    if (type != "linear" && type != "catmullrom") cursor.invalidate();
    ReadCameraControlPoints(cursor);
    const auto progress = cursor.count(cursor.var32(), 9);
    for (std::uint32_t i = 0; i < progress && cursor.valid(); ++i) {
        const auto alpha = cursor.finiteFloat();
        if (alpha < 0 || alpha > 1 || cursor.finiteFloat() < 0) cursor.invalidate();
        if (cursor.boolean()) ReadCameraEaseName(cursor);
    }
    const auto rotations = cursor.count(cursor.var32(), 17);
    for (std::uint32_t i = 0; i < rotations && cursor.valid(); ++i) {
        ReadCameraFloats(cursor, 3);
        if (cursor.finiteFloat() < 0) cursor.invalidate();
        if (cursor.boolean()) ReadCameraEaseName(cursor);
    }
}

struct CameraInstructionFields {
    std::uint32_t preset{};
    std::size_t viewOffset{};
    std::size_t entityOffset{};
    std::size_t defaultPreset{};
    std::size_t afterSet{};
    std::size_t afterFade{};
    std::size_t afterTarget{};
    std::string_view fovEase;
    std::size_t splineFlag{};
    std::size_t splineIdentifier{};
    std::size_t afterSpline{};
    bool loadFromJson{};
};

inline void ReadCameraSplineInstruction(PacketCursor& cursor) {
    cursor.finiteFloat(); // Total time
    if (cursor.byte() > 1) cursor.invalidate(); // Curve type
    ReadCameraControlPoints(cursor);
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
}

inline CameraInstructionFields ReadCameraInstruction(PacketCursor& cursor) {
    CameraInstructionFields fields;
    if (cursor.boolean()) { // Set
        fields.preset = cursor.little32();
        if (cursor.boolean()) {
            if (cursor.byte() >= 32) cursor.invalidate();
            cursor.finiteFloat();
        }
        for (const unsigned dimensions : {3, 2, 3}) {
            ReadOptionalCameraFloats(cursor, dimensions);
        }
        fields.viewOffset = cursor.offset();
        ReadOptionalCameraFloats(cursor, 2);
        fields.entityOffset = cursor.offset();
        ReadOptionalCameraFloats(cursor, 3);
        fields.defaultPreset = cursor.offset();
        ReadOptionalCameraBool(cursor); // Default
        cursor.boolean(); // Ignore starting values
    }
    fields.afterSet = cursor.offset();
    ReadOptionalCameraBool(cursor); // Clear
    if (cursor.boolean()) { // Fade
        ReadOptionalCameraFloats(cursor, 3); // Fade in, wait, fade out
        ReadOptionalCameraFloats(cursor, 3); // Native RGB uses three floats.
    }
    fields.afterFade = cursor.offset();
    if (cursor.boolean()) { // Target
        ReadOptionalCameraFloats(cursor, 3);
        cursor.little64(); // Actor unique ID
    }
    ReadOptionalCameraBool(cursor); // Remove target
    fields.afterTarget = cursor.offset();
    if (cursor.boolean()) { // Field of view
        ReadCameraFloats(cursor, 2);
        fields.fovEase = ReadCameraEaseName(cursor);
        cursor.boolean(); // Clear field of view
    }
    fields.splineFlag = cursor.offset();
    if (cursor.boolean()) {
        ReadCameraSplineInstruction(cursor);
        fields.splineIdentifier = cursor.offset();
        cursor.string();
        fields.loadFromJson = cursor.boolean();
        fields.afterSpline = cursor.offset();
    }
    if (cursor.boolean()) cursor.little64(); // Attach to actor unique ID
    ReadOptionalCameraBool(cursor); // Detach
    return fields;
}

} // namespace detail

[[nodiscard]] inline bool ValidateCameraSplineDefinitions(std::string_view body) {
    detail::PacketCursor cursor(body);
    const auto count = cursor.count(cursor.var32(), 18);
    for (std::uint32_t i = 0; i < count && cursor.valid(); ++i) detail::ReadCameraSplineDefinition(cursor);
    return cursor.finished();
}

[[nodiscard]] inline bool ValidateP2225CameraInstruction(std::string_view body) {
    detail::PacketCursor cursor(body);
    detail::ReadCameraInstruction(cursor);
    return cursor.finished();
}

} // namespace magicstar::packet_adapters
