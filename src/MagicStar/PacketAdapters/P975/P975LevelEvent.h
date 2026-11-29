#pragma once

#include <array>
#include <bit>
#include <cmath>
#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225Item.h"
#include "MagicStar/PacketAdapters/P975/P975BlockProjection.h"

namespace magicstar::packet_adapters {
enum class P975LevelEventStatus { Converted, Malformed, Unsupported, TooLarge };

[[nodiscard]] inline P975LevelEventStatus ConvertP2225LevelEventGenericToP975(
    std::string_view body, std::string& output) {
    using Status = P975LevelEventStatus;
    constexpr std::size_t kPositionBudget = 4096;
    if (body.size() > 1024U * 1024U) return Status::TooLarge;
    detail::StartGameCursor cursor(body);
    const auto event = cursor.signed32();
    if (!cursor.valid()) return Status::Malformed;
    // CB975 retains v361's bare compound payload, not a named NBT root.
    // Only schemas shared with the target are accepted; no opaque NBT route.
    if (event != 9801 && event != 2026) return Status::Unsupported;
    const auto start = cursor.offset();
    if (!detail::ReadNetworkNbtPayload(cursor, 10, 0) || !cursor.finished())
        return Status::Malformed;
    const detail::NetworkNbtValueView compound{10, body.substr(start), 0};
    std::string converted(body.substr(0, start));
    const auto retain = [&](std::string_view name, detail::NetworkNbtValueView value) {
        converted.push_back(static_cast<char>(value.type));
        wire::appendVarUInt32(converted, static_cast<std::uint32_t>(name.size()));
        converted.append(name);
        converted.append(value.payload);
    };
    unsigned seen = 0;
    std::array<std::uint8_t, kPositionBudget> axes{};
    std::int32_t positions = 0;
    Status status = Status::Converted;
    const auto valid = detail::VisitNetworkNbtFields(compound,
        [&](std::string_view name, detail::NetworkNbtValueView value) {
            detail::StartGameCursor field(value.payload);
            unsigned flag = 0;
            if (event == 9801) {
                if (name != "ableToSleep" && name != "overworldPlayerCount" && name != "sleepingPlayerCount")
                    return true;
                if (value.type != 3) return false;
                const auto count = field.signed32();
                if (name == "ableToSleep") {
                    if (count != 0 && count != 1) return false;
                    flag = 1;
                } else if (name == "overworldPlayerCount") {
                    if (count < 0) return false;
                    flag = 2;
                } else if (name == "sleepingPlayerCount") {
                    if (count < 0) return false;
                    flag = 4;
                }
            } else if (name == "size") {
                if (value.type != 3) return false;
                positions = field.signed32();
                if (positions < 0) return false;
                if (static_cast<std::size_t>(positions) > kPositionBudget) {
                    status = Status::TooLarge;
                    return false;
                }
                flag = 16;
            } else {
                if (name != "originX" && name != "originY" && name != "originZ" && name != "radius" &&
                    !name.starts_with("pos")) return true;
                if (value.type != 5) return false;
                const auto coordinate = std::bit_cast<float>(field.little32());
                if (!field.finished() || !std::isfinite(coordinate)) return false;
                if (name == "originX") flag = 1;
                else if (name == "originY") flag = 2;
                else if (name == "originZ") flag = 4;
                else if (name == "radius") {
                    if (coordinate < 0) return false;
                    flag = 8;
                } else {
                    if (!name.starts_with("pos") || name.size() < 5) return false;
                    unsigned axis = 0;
                    if (name.back() == 'x') axis = 1;
                    else if (name.back() == 'y') axis = 2;
                    else if (name.back() == 'z') axis = 4;
                    else return false;
                    const auto digits = name.substr(3, name.size() - 4);
                    if (digits.size() > 1 && digits.front() == '0') return false;
                    std::size_t index = 0;
                    for (const auto digit : digits) {
                        if (digit < '0' || digit > '9') return false;
                        const auto component = static_cast<unsigned>(digit - '0');
                        if (index > (kPositionBudget - 1 - component) / 10)
                            return false;
                        index = index * 10 + component;
                    }
                    if ((axes[index] & axis) != 0) return false;
                    axes[index] |= static_cast<std::uint8_t>(axis);
                    retain(name, value);
                    return true;
                }
            }
            if ((seen & flag) != 0 || !field.finished()) return false;
            seen |= flag;
            retain(name, value);
            return true;
        });
    if (!valid) return status == Status::TooLarge ? status : Status::Unsupported;
    if (seen != (event == 9801 ? 7U : 31U)) return Status::Unsupported;
    if (event == 2026) {
        // Positions are coordinates, with no block runtime-ID reference.
        for (std::size_t index = 0; index < axes.size(); ++index) {
            if (axes[index] != (index < static_cast<std::size_t>(positions) ? 7 : 0))
                return Status::Unsupported;
        }
    }
    converted.push_back('\0');
    output.swap(converted);
    return Status::Converted;
}

template <auto ProjectBlock>
[[nodiscard]] inline P975LevelEventStatus ConvertP2225LevelEventForLegacy(
    std::string_view body, std::string& output) {
    using Status = P975LevelEventStatus;
    if (body.size() > 64U * 1024U) return Status::TooLarge;
    detail::P2225InventoryCursor cursor(body);
    const auto event = cursor.signed32();
    for (unsigned i = 0; i < 3; ++i) {
        auto component = cursor.take(4);
        if (!cursor.valid() || !std::isfinite(std::bit_cast<float>(wire::little32(component))))
            return Status::Malformed;
    }
    const auto data_start = cursor.offset();
    const auto extra = cursor.signed32();
    if (!cursor.finished()) return Status::Malformed;
    switch (event) {
    case 2001:
    case 2021: {
        // Particle appearance must use strict projection, never a terrain alias.
        auto block = ProjectBlock(std::bit_cast<std::uint32_t>(extra));
        if (!block) return Status::Unsupported;
        std::string converted(body.substr(0, data_start));
        wire::appendVarUInt32(converted, (*block << 1) ^ (0U - (*block >> 31)));
        output.swap(converted);
        return Status::Converted;
    }
    case 2015:
        if (extra != 8) return Status::Unsupported;
        break;
    case 1051: // Experience orb pickup uses zero event data on the native path.
    case 2025:
    case 3601:
        if (extra != 0) return Status::Unsupported;
        break;
    case 3600:
    case 3602:
        if (extra < 0) return Status::Unsupported;
        break;
    case 3001: case 3002: case 3003: case 3004:
        break;
    default:
        return Status::Unsupported;
    }
    std::string converted(body);
    output.swap(converted);
    return Status::Converted;
}

[[nodiscard]] inline P975LevelEventStatus ConvertP2225LevelEventToP975(
    std::string_view body, std::string& output) {
    return ConvertP2225LevelEventForLegacy<ProjectP2225BlockNetworkIdToP975>(body, output);
}

[[nodiscard]] inline P975LevelEventStatus ConvertP2225BlockEventToP975(
    std::string_view body, std::string& output) {
    using Status = P975LevelEventStatus;
    if (body.size() > 1024) return Status::TooLarge;
    // Both pinned SDKs and CB v291 use x/z signed, y unsigned BlockPos.
    detail::P2225InventoryCursor cursor(body);
    (void)cursor.signed32();
    (void)cursor.var32();
    (void)cursor.signed32();
    const auto type = cursor.signed32();
    const auto extra = cursor.signed32();
    if (!cursor.finished()) return Status::Malformed;
    // Chest state data is a native opener count; it is not a block runtime ID.
    if (type != 1 || extra < 0) return Status::Unsupported;
    std::string converted(body);
    output.swap(converted);
    return Status::Converted;
}
} // namespace magicstar::packet_adapters
