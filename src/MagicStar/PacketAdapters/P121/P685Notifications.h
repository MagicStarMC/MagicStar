#pragma once

#include "MagicStar/PacketAdapters/P121/P121Actor.h"
#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P2168/P2168LegacyTelemetry.h"
#include "MagicStar/PacketAdapters/P2168/P2168PositionTracking.h"
#include "MagicStar/PacketAdapters/P2193/P2193EducationContent.h"
#include "MagicStar/PacketAdapters/P944/P944Registry.h"

namespace magicstar::packet_adapters {

namespace detail {

inline void Append685Signed(std::string& target, std::int32_t value) {
    wire::appendVarUInt32(target, (static_cast<std::uint32_t>(value) << 1) ^ (value < 0 ? UINT32_MAX : 0U));
}

// Before 898 the event type selects the payload. The separate variant
// ordinal and byte-sized interaction kind start with the modern layout.
[[nodiscard]] inline bool WriteLegacyEvent(const std::string& validated, std::string& output, int protocol = 685) {
    PacketCursor cursor(validated);
    cursor.var64();
    const auto type = cursor.signed32();
    cursor.boolean();
    std::string target(validated, 0, cursor.offset());
    cursor.var32(); // The old client selects the payload from the event type alone.
    switch (type) {
    case 0:
        Append685Signed(target, cursor.byte());
        break;
    case 1: {
        const auto start = cursor.offset();
        cursor.var64();
        // The actor being interacted with was first carried by 1.20.80.
        if (protocol >= 671) target.append(validated, start, cursor.offset() - start);
        Append685Signed(target, cursor.byte());
        break;
    }
    case 5: {
        // 2225 sends unsigned color first. The 685 reader expects three signed VarInts.
        const auto color = std::bit_cast<std::int32_t>(cursor.var32());
        const auto potionId = std::bit_cast<std::int16_t>(cursor.little16());
        Append685Signed(target, potionId);
        Append685Signed(target, color);
        Append685Signed(target, std::bit_cast<std::int16_t>(cursor.little16()));
        break;
    }
    case 15: case 16: case 17:
        if (type != 17) Append685Signed(target, cursor.byte());
        Append685Signed(target, std::bit_cast<std::int16_t>(cursor.little16()));
        break;
    }
    if (!cursor.valid()) return false;
    target.append(validated, cursor.offset());
    output.swap(target);
    return true;
}

template <typename Binding>
[[nodiscard]] inline bool ConvertP685Event(std::string_view body, const Binding* binding,
                                           std::string& output) {
    std::string validated;
    if (ProjectP2225LegacyTelemetry(body, 512, [binding](std::int32_t id) -> std::optional<std::int32_t> {
        if (!binding || binding->protocol() != 685) return std::nullopt;
        return binding->TargetId(id);
    }, validated) != P2168TelemetryStatus::Converted) return false;
    return WriteLegacyEvent(validated, output);
}

[[nodiscard]] inline bool ConvertP685Volume(std::uint32_t id, std::string_view body, std::string& output) {
    PacketCursor cursor(body);
    cursor.var32();
    std::string target;
    std::size_t copied = 0;
    if (id == 166) {
        if (!ReadNetworkNbtCompound(cursor)) return false;
        cursor.string();
        cursor.string();
        for (int bound = 0; bound < 2; ++bound) {
            cursor.var32();
            target.append(body.substr(copied, cursor.offset() - copied));
            wire::appendVarUInt32(target, static_cast<std::uint32_t>(cursor.signed32()));
            copied = cursor.offset();
            cursor.var32();
        }
    }
    cursor.signed32();
    if (id == 166) cursor.string();
    if (!cursor.finished()) return false;
    target.append(body.substr(copied));
    output.swap(target);
    return true;
}

} // namespace detail

[[nodiscard]] inline bool ConvertEarlyP121Transfer(int protocol, std::string_view body, std::string& output) {
    if (protocol != 685 && protocol != 686 && protocol != 712 && protocol != 729) return false;
    detail::PacketCursor cursor(body);
    if (cursor.readString().empty() || !cursor.little16()) return false;
    const auto addressEnd = cursor.offset();
    cursor.boolean();
    const auto reloadEnd = cursor.offset();
    // Gathering joins cannot be represented by a host and port alone.
    if (cursor.boolean() || !cursor.finished()) return false;
    output.assign(body.substr(0, protocol == 729 ? reloadEnd : addressEnd));
    return true;
}

// nullopt leaves ordinary packets to the shared pipeline. A failed projection
// must never retry the same bytes via the native passthrough list.
[[nodiscard]] inline std::optional<bool> ProjectP685Notification(
    std::uint32_t id, std::string_view body, std::string& output, const P944ItemBinding* binding = nullptr) {
    detail::PacketCursor cursor(body);
    switch (id) {
    case 16:
        for (int axis = 0; axis < 3; ++axis) cursor.finiteFloat();
        break;
    case 54:
        cursor.string();
        cursor.string();
        if (cursor.little32() > 8) return false;
        break;
    case 55:
        cursor.vars(5);
        cursor.skip(8);
        break;
    case 65:
        return detail::ConvertP685Event(body, binding, output);
    case 89: case 95: case 99: case 109: case 150: case 195: case 304:
        if (!ValidateP2193EducationNotification(id, body)) return false;
        output.assign(body);
        return true;
    case 91: {
        const auto uuid = cursor.readBytes(16);
        const auto redirect = cursor.byte();
        if (!cursor.finished() || redirect > 2) return false;
        auto target = detail::P121ResourcePackUuidText(uuid);
        target.insert(0, 1, '\x24');
        target.push_back(static_cast<char>(redirect));
        output.swap(target);
        return true;
    }
    case 133:
        cursor.string();
        if (cursor.boolean() && !detail::ReadNetworkNbtCompound(cursor)) return false;
        if (cursor.byte() > 2) return false;
        break;
    case 134:
        if (!detail::ReadNetworkNbtCompound(cursor)) return false;
        break;
    case 137: {
        cursor.string();
        cursor.string();
        cursor.booleans(2);
        cursor.string();
        cursor.string();
        const auto options = cursor.offset();
        const bool capabilities = cursor.boolean();
        const bool hasModify = capabilities && cursor.boolean();
        const bool modify = hasModify && cursor.boolean();
        const auto rest = cursor.offset();
        if (cursor.boolean()) cursor.string();
        cursor.boolean();
        if (cursor.boolean()) {
            cursor.string();
            cursor.string();
        }
        if (!cursor.finished()) return false;
        std::string target(body.substr(0, options));
        target.push_back(static_cast<char>(hasModify));
        if (hasModify) target.push_back(static_cast<char>(modify));
        target.append(body.substr(rest));
        output.swap(target);
        return true;
    }
    case 153:
        if (!ValidateP2168PositionTrackingBroadcast(body)) return false;
        output.assign(body);
        return true;
    case 155:
        cursor.var64();
        cursor.string();
        break;
    case 166: case 167:
        return detail::ConvertP685Volume(id, body, output);
    case 168:
        if (cursor.byte() > 2) return false;
        break;
    case 169:
        cursor.skip(8);
        if (const auto action = cursor.signed32(); action < 0 || action > 1) return false;
        for (int field = 0; field < 4; ++field) cursor.string();
        break;
    case 170:
        cursor.string();
        cursor.string();
        break;
    case 177:
        if (cursor.readString().empty()) return false;
        cursor.string();
        break;
    case 181:
        cursor.string();
        if (const auto action = cursor.little32(); action < 1 || action > 18) return false;
        cursor.string();
        break;
    case 183:
        if (const auto action = cursor.signed32(); action < 0 || action > 2) return false;
        cursor.var32();
        cursor.string();
        break;
    case 192:
        cursor.finiteFloat();
        cursor.finiteFloat();
        break;
    case 197:
        return ConvertP2225UpdateAbilitiesToP121(685, body, output) == P2225ActorDataConversionStatus::Converted;
    case 309:
        cursor.skip(4);
        break;
    default:
        return std::nullopt;
    }
    if (!cursor.finished()) return false;
    output.assign(body);
    return true;
}

} // namespace magicstar::packet_adapters
