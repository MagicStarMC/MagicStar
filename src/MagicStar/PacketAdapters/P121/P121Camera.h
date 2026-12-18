#pragma once

#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P2225/P2225CameraMotion.h"

namespace magicstar::packet_adapters {

namespace detail {

// The historical byte tables disagree on the other names. A linear transition
// keeps the requested FOV, duration and clear operation without guessing a code.
inline char P121FovEase(std::string_view name) {
    if (name == "spring") return 1;
    if (name == "in_expo") return 17;
    if (name == "out_expo") return 18;
    if (name == "in_out_expo") return 19;
    if (name == "in_circ") return 20;
    if (name == "out_circ") return 21;
    if (name == "in_out_circ") return 22;
    return 0;
}

// A validated inline curve on 859–898 has the same frame counts, times and
// values as 2225, but neither frame list has an easing field.
inline void AppendP121CameraCurve(std::string_view curve, std::string& target) {
    PacketCursor cursor(curve);
    cursor.skip(5); // duration and curve type
    ReadCameraControlPoints(cursor);
    std::size_t start = 0;
    for (const unsigned width : {8U, 16U}) {
        const auto count = cursor.var32();
        for (std::uint32_t i = 0; i < count; ++i) {
            cursor.skip(width);
            target.append(curve.substr(start, cursor.offset() - start));
            cursor.string();
            start = cursor.offset();
        }
    }
    target.append(curve.substr(start));
}

} // namespace detail

[[nodiscard]] inline bool ConvertLegacyCameraInstruction(
    int protocol, std::string_view body, std::uint32_t publishedPresets, std::string& output) {
    if ((!P121ReadinessBit(protocol) && protocol != 924 && protocol != 944) || body.size() > 1024U * 1024U)
        return false;
    detail::PacketCursor cursor(body);
    const auto fields = detail::ReadCameraInstruction(cursor);
    if (!cursor.finished()) return false;
    std::string target;
    // The published directory retains native order. 712 readers disagree on
    // the view offset flag, so keep the independent operations in that build.
    if (fields.afterSet > 1 && fields.preset < publishedPresets && protocol != 712) {
        const auto end = protocol < 729 ? fields.viewOffset :
                         protocol < 748 ? fields.entityOffset : fields.defaultPreset;
        target.append(body.substr(0, end));
        const auto afterDefault = fields.afterSet - (protocol < 818 ? 1 : 0);
        target.append(body.substr(fields.defaultPreset, afterDefault - fields.defaultPreset));
    } else {
        target.push_back('\0');
    }
    const auto end = protocol < 712 ? fields.afterFade : fields.afterTarget;
    target.append(body.substr(fields.afterSet, end - fields.afterSet));
    if (protocol >= 924) {
        target.append(body.substr(fields.afterTarget, fields.splineFlag - fields.afterTarget));
    } else if (protocol >= 827) {
        if (!fields.fovEase.empty()) {
            target.append(body.substr(fields.afterTarget, 9));
            target.push_back(detail::P121FovEase(fields.fovEase));
            target.push_back(body[fields.splineFlag - 1]);
        } else {
            target.push_back('\0');
        }
    }
    if (protocol == 944) {
        target.append(body.substr(fields.splineFlag));
    } else if (protocol >= 859) {
        if (fields.afterSpline && !fields.loadFromJson) {
            target.push_back('\1');
            const auto first = fields.splineFlag + 1;
            const auto curve = body.substr(first, fields.splineIdentifier - first);
            if (protocol == 924) target.append(curve);
            else detail::AppendP121CameraCurve(curve, target);
        } else {
            target.push_back('\0');
        }
        target.append(body.substr(fields.afterSpline ? fields.afterSpline : fields.splineFlag + 1));
    }
    if (target.find_first_not_of('\0') == std::string::npos) return false;
    output.swap(target);
    return true;
}

} // namespace magicstar::packet_adapters
