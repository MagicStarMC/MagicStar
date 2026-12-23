#pragma once

#include "MagicStar/Common/PacketCursor.h"

#include <algorithm>
#include <array>
#include <string>

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP671SelfAttributesPacketId = 29;
inline constexpr std::uint32_t kP671SelfMotionPacketId = 40;
inline constexpr std::uint32_t kP671SelfAbilitiesPacketId = 187;

// 671 and 2225 have the same clientbound motion payload. Forward it
// byte-for-byte, but only for the actor already announced as this player.
[[nodiscard]] inline bool ProjectP2225SelfMotionToP671(
    std::string_view body, std::uint64_t playerRuntimeId, std::string& target) {
    if (!playerRuntimeId || body.size() > 32) return false;
    detail::PacketCursor cursor(body);
    if (cursor.var64() != playerRuntimeId) return false;
    for (unsigned i = 0; i < 3; ++i) cursor.finiteFloat();
    cursor.var64();
    if (!cursor.finished()) return false;
    target.assign(body);
    return true;
}

// 671's attribute rows have no separate default min/max. Keep the already
// equivalent vanilla profile, never collapse an independently modified range
// or introduce a modern attribute ID into the old client's movement state.
[[nodiscard]] inline bool ProjectP2225SelfAttributesToP671(
    std::string_view body, std::uint64_t playerRuntimeId, std::string& target) {
    constexpr std::array<std::string_view, 15> names{
        "minecraft:absorption", "minecraft:attack_damage", "minecraft:fall_damage",
        "minecraft:follow_range", "minecraft:health", "minecraft:knockback_resistance",
        "minecraft:lava_movement", "minecraft:luck", "minecraft:movement",
        "minecraft:player.exhaustion", "minecraft:player.experience", "minecraft:player.hunger",
        "minecraft:player.level", "minecraft:player.saturation", "minecraft:underwater_movement",
    };
    if (!playerRuntimeId || body.size() > 8192) return false;
    detail::PacketCursor cursor(body);
    if (cursor.var64() != playerRuntimeId) return false;
    const auto count = cursor.count(cursor.var32(), 26);
    if (!cursor.valid() || count > names.size()) return false;
    std::array<bool, names.size()> seen{};
    std::string converted;
    converted.reserve(body.size());
    std::size_t copied = 0;
    for (std::uint32_t row = 0; row < count; ++row) {
        const auto minimum = cursor.finiteFloat();
        const auto maximum = cursor.finiteFloat();
        const auto value = cursor.finiteFloat();
        const auto rest = cursor.offset();
        const auto defaultMin = cursor.finiteFloat();
        const auto defaultMax = cursor.finiteFloat();
        if (defaultMin != minimum || defaultMax != maximum || minimum > maximum ||
            value < minimum || value > maximum) return false;
        converted.append(body.substr(copied, rest - copied));
        copied = cursor.offset();
        const auto defaultValue = cursor.finiteFloat();
        const auto name = cursor.readString();
        const auto found = std::find(names.begin(), names.end(), name);
        if (!cursor.valid() || found == names.end() || defaultValue < minimum || defaultValue > maximum) return false;
        const auto index = static_cast<std::size_t>(found - names.begin());
        if (seen[index]) return false;
        seen[index] = true;
        const auto modifiers = cursor.count(cursor.var32(), 15);
        if (modifiers > 32) return false;
        for (std::uint32_t i = 0; i < modifiers; ++i) {
            const auto id = cursor.readString();
            const auto modifierName = cursor.readString();
            cursor.finiteFloat();
            const auto operation = cursor.little32();
            const auto operand = cursor.little32();
            cursor.boolean();
            if (!cursor.valid() || id.empty() || id.size() > 128 || modifierName.size() > 128 ||
                operation > 3 || operand > 2) return false;
        }
    }
    cursor.var64();
    if (!cursor.finished()) return false;
    converted.append(body.substr(copied));
    target.swap(converted);
    return true;
}

// The old build has no vertical-flight speed or loading-screen layer. Only
// preserve native ordinary non-flight base capabilities; never downgrade a
// more complex set of real permission layers into a misleading legacy one.
[[nodiscard]] inline bool ProjectP2225SelfAbilitiesToP671(
    std::string_view body, std::int64_t playerUniqueId, std::string& target) {
    if (!playerUniqueId || body.size() != 33) return false;
    detail::PacketCursor cursor(body);
    if (cursor.little64() != std::bit_cast<std::uint64_t>(playerUniqueId)) return false;
    const auto playerPermission = cursor.byte();
    const auto commandPermission = cursor.byte();
    const auto layerCount = cursor.var32();
    const auto layer = cursor.little16();
    const auto masksAt = cursor.offset();
    const auto set = cursor.little32();
    const auto values = cursor.little32();
    const auto flyAt = cursor.offset();
    const auto fly = cursor.finiteFloat();
    const auto vertical = cursor.finiteFloat();
    const auto walkAt = cursor.offset();
    const auto walk = cursor.finiteFloat();
    constexpr auto activeFlightOrPrivilege = (1U << 6) | (1U << 7) | (1U << 8) |
        (1U << 9) | (1U << 10) | (1U << 11) | (1U << 12) | (1U << 16) | (1U << 17) | (1U << 18);
    if (!cursor.finished() || playerPermission > 1 || commandPermission != 0 ||
        layerCount != 1 || layer != 1 || ((set | values) >> 20) != 0 ||
        ((set & values) & activeFlightOrPrivilege) != 0 ||
        (vertical != 0.0F && vertical != 1.0F) || fly < 0.0F || walk < 0.0F ||
        (!(set & (1U << 13)) && fly != 0.0F) || (!(set & (1U << 14)) && walk != 0.0F)) return false;

    // The canonical one-layer count uses one byte on both wires. Preserve
    // the old bits and horizontal fields without inheriting other routes.
    std::string converted(body.substr(0, masksAt));
    constexpr auto oldMask = (1U << 19) - 1;
    for (const auto mask : {set & oldMask, values & oldMask}) {
        for (unsigned shift = 0; shift < 32; shift += 8)
            converted.push_back(static_cast<char>((mask >> shift) & 0xffU));
    }
    converted.append(body.substr(flyAt, sizeof(float)));
    converted.append(body.substr(walkAt, sizeof(float)));
    target.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
