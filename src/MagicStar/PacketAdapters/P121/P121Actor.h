#pragma once

#include "MagicStar/PacketAdapters/P975/P975Actor.h"

namespace magicstar::packet_adapters {
namespace detail {

// The caller has already validated the complete 2225 envelope. Older layers
// have only horizontal fly and walk speeds, and reserve bit 19 in both masks.
[[nodiscard]] inline bool AppendP121AbilityData(
    int protocol, StartGameCursor& cursor, std::string& target) {
    constexpr std::uint32_t legacyMask = (1U << 19) - 1;
    constexpr std::uint32_t nativeMask = (1U << 20) - 1;
    target.append(cursor.readBytes(10));
    const auto layers = cursor.count(cursor.var32(), 22);
    if (layers > 127) return false;
    const auto countOffset = target.size();
    target.push_back('\0');
    std::uint8_t retained = 0;
    for (std::uint32_t i = 0; i < layers && cursor.valid(); ++i) {
        const auto type = cursor.little16();
        const auto abilities = cursor.little32();
        const auto values = cursor.little32();
        const auto flySpeed = cursor.readBytes(4);
        cursor.skip(4);
        const auto walkSpeed = cursor.readBytes(4);
        if (type > 5 || ((abilities | values) & ~nativeMask)) return false;
        if (type == 5 && protocol <= 686) continue; // No loading-screen layer before 712.
        target.push_back(static_cast<char>(type));
        target.push_back('\0');
        for (const auto mask : {abilities & legacyMask, values & legacyMask}) {
            for (unsigned shift = 0; shift < 32; shift += 8)
                target.push_back(static_cast<char>(mask >> shift));
        }
        target.append(flySpeed);
        target.append(walkSpeed);
        ++retained;
    }
    target[countOffset] = static_cast<char>(retained);
    return cursor.valid();
}

[[nodiscard]] inline std::string_view ReadActorLinkWithoutAngularVelocity(
    std::string_view body, StartGameCursor& cursor) {
    const auto begin = cursor.offset();
    cursor.var64();
    cursor.var64();
    cursor.byte();
    cursor.booleans(2);
    const auto end = cursor.offset();
    cursor.finiteFloat();
    return cursor.valid() ? body.substr(begin, end - begin) : std::string_view{};
}

} // namespace detail

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225UpdateAbilitiesToP121(
    int protocol, std::string_view body, std::string& output) {
    using Status = P2225ActorDataConversionStatus;
    if (protocol >= 776) return ConvertP2225UpdateAbilitiesToP975(body, output);
    if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
    detail::StartGameCursor validate(body);
    detail::ReadP2225AbilityData(validate);
    if (!validate.finished()) return Status::Malformed;
    detail::StartGameCursor cursor(body);
    std::string target;
    target.reserve(body.size());
    if (!detail::AppendP121AbilityData(protocol, cursor, target)) return Status::Unsupported;
    output.swap(target);
    return Status::Converted;
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225UpdateAttributesToP121(
    int protocol, std::string_view body, std::string& output) {
    using Status = P2225ActorDataConversionStatus;
    if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
    detail::StartGameCursor cursor(body);
    cursor.var64(); // Runtime actor ID.
    const auto runtimeEnd = cursor.offset();
    const auto attributes = cursor.count(cursor.var32(), 26);
    std::string rows;
    rows.reserve(body.size());
    std::uint32_t retained = 0;
    for (std::uint32_t index = 0; index < attributes && cursor.valid(); ++index) {
        const auto start = cursor.offset();
        // The two default bounds between Value and Default were added in 729.
        const auto minimum = cursor.finiteFloat();
        const auto maximum = cursor.finiteFloat();
        const auto value = cursor.finiteFloat();
        const auto defaultMinimum = cursor.finiteFloat();
        const auto defaultMaximum = cursor.finiteFloat();
        const auto defaultStart = cursor.offset();
        const auto defaultValue = cursor.finiteFloat();
        const auto name = cursor.readString();
        const auto modifiers = cursor.count(cursor.var32(), 15);
        for (std::uint32_t i = 0; i < modifiers && cursor.valid(); ++i) {
            cursor.string(); // Modifier ID.
            cursor.string(); // Name.
            cursor.finiteFloat();
            cursor.skip(8); // Fixed int32 operation and operand.
            cursor.boolean();
        }
        // These native physics attributes are absent from early 1.21 clients.
        if (detail::IsPostP121PhysicsAttribute(name)) continue;
        // Stock 1.21 uses [0, 1]. Preserve custom ranges and actual negative effects.
        if (name == "minecraft:knockback_resistance" && minimum == -2 && defaultMinimum == -2 &&
            maximum == 1 && defaultMaximum == 1 && defaultValue == 0 && value >= 0) {
            rows.append(4, '\0');
            rows.append(body.substr(start + 4, 8));
            if (protocol >= 729) {
                rows.append(4, '\0');
                rows.append(body.substr(start + 16, 4));
            }
        } else {
            rows.append(body.substr(start, protocol < 729 ? 12 : defaultStart - start));
        }
        rows.append(body.substr(defaultStart, cursor.offset() - defaultStart));
        ++retained;
    }
    const auto tick = cursor.offset();
    cursor.var64(); // Simulation tick.
    if (!cursor.finished()) return Status::Malformed;
    std::string target(body.substr(0, runtimeEnd));
    wire::appendVarUInt32(target, retained);
    target.append(rows);
    target.append(body.substr(tick));
    output.swap(target);
    return Status::Converted;
}

[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225SetActorLinkToP121(
    std::string_view body, std::string& output) {
    using Status = P2225ActorDataConversionStatus;
    detail::StartGameCursor cursor(body);
    const auto link = detail::ReadActorLinkWithoutAngularVelocity(body, cursor);
    if (!cursor.finished()) return Status::Malformed;
    std::string target(link);
    output.swap(target);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
