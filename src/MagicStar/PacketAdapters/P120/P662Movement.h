#pragma once

#include "MagicStar/PacketAdapters/P120/P671Movement.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP662SelfMovePacketId = 19;
inline constexpr std::uint32_t kP662SelfMotionPacketId = 40;
inline constexpr std::uint32_t kP662MovementInputPacketId = 144;
inline constexpr std::uint32_t kP662PredictionCorrectionPacketId = 161;
inline constexpr std::size_t kP662MovementFrameBudget = 128;

// 662 Cloudburst v662 + v527 and PocketMine 5.13 agree on this non-VR
// input shape, unsigned interaction model and accepted flag ordinals.
// Variants carrying block/item actions or predicted vehicles are not shared.
[[nodiscard]] inline PlayerAuthInputConversionStatus ProjectP662OrdinaryMovementToP2225(
    std::string_view frame, std::string& target) {
    return detail::ProjectP120LegacyPlainMovementToP2225(
        frame, target, kP662MovementInputPacketId, kP662MovementFrameBudget);
}

[[nodiscard]] inline bool ProjectP2225SelfMoveToP662(
    std::string_view body, std::uint64_t playerRuntimeId, std::string& target) {
    return detail::ProjectP120SelfMoveWithoutTeleport(body, playerRuntimeId, target);
}

// 662 explicitly added a tick to SetActorMotion. The independently
// verified native and 662 ordinary self bodies match byte-for-byte.
[[nodiscard]] inline bool ProjectP2225SelfMotionToP662(
    std::string_view body, std::uint64_t playerRuntimeId, std::string& target) {
    if (!playerRuntimeId || body.size() > 32) return false;
    detail::PlayerAuthInputCursor source(body);
    if (source.var64() != playerRuntimeId || !source.floats(3) || !source.var64() || !source.end()) return false;
    target.assign(body);
    return true;
}

// Unlike 671, 662 has a trailing correction discriminator. Its correct
// Player value is zero (Cloudburst; later PocketMine fixes its swapped
// named constants). Leave vehicle corrections unrepresentable.
[[nodiscard]] inline bool ProjectP2225PlayerCorrectionToP662(std::string_view body, std::string& target) {
    const auto correction = detail::ReadP2225PlainPlayerCorrection(body);
    if (!correction) return false;
    std::string converted(correction->positionAndDelta);
    converted.append(correction->groundedAndTick);
    converted.push_back('\0');
    target.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
