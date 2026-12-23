#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/P120/P671Movement.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP120Pre662MovementInputPacketId = 144;
inline constexpr std::size_t kP120Pre662MovementFrameBudget = 128;

namespace detail {

struct P120Pre662MovementProfile {
    bool clientAckServerData;
    bool playerCorrectionWithoutType;
};

[[nodiscard]] constexpr std::optional<P120Pre662MovementProfile> P120Pre662Profile(std::uint32_t protocol) {
    switch (protocol) {
    case 589:
    case 594:
    case 618:
        return P120Pre662MovementProfile{false, true};
    case 622:
    case 630:
        return P120Pre662MovementProfile{true, true};
    case 649:
        // Cloudburst writes one more byte than the contemporary PocketMine
        // and Go codecs. Until native evidence resolves this, do not guess.
        return P120Pre662MovementProfile{true, false};
    default:
        return std::nullopt;
    }
}

} // namespace detail

[[nodiscard]] constexpr bool HasP120Pre662ProvenPlayerCorrection(std::uint32_t protocol) {
    const auto profile = detail::P120Pre662Profile(protocol);
    return profile && profile->playerCorrectionWithoutType;
}

// #144 only. The caller must still enforce the current authenticated
// generation, real spawn and native initialization before forwarding input.
[[nodiscard]] inline PlayerAuthInputConversionStatus ProjectP120Pre662OrdinaryMovementToP2225(
    std::uint32_t protocol, std::string_view frame, std::string& output) {
    using Status = PlayerAuthInputConversionStatus;
    const auto profile = detail::P120Pre662Profile(protocol);
    if (!profile) return Status::Unsupported;
    if (frame.size() > kP120Pre662MovementFrameBudget) return Status::TooLarge;
    if (!profile->clientAckServerData) {
        // Only this prefix fact differs for our bounded keyboard/classic
        // touch subset. Do not teach pre-622 inputs the newer ACK bit.
        std::size_t offset = 0;
        if (wire::readVarUInt<std::uint32_t>(frame, offset) != kP120Pre662MovementInputPacketId ||
            frame.size() - offset < 8 * sizeof(float))
            return Status::Malformed;
        offset += 8 * sizeof(float);
        const auto flags = wire::readVarUInt<std::uint64_t>(frame, offset);
        if (!flags) return Status::Malformed;
        if (*flags & p671_movement::kClientAckServerData) return Status::Unsupported;
    }
    return detail::ProjectP120LegacyPlainMovementToP2225(
        frame, output, kP120Pre662MovementInputPacketId, kP120Pre662MovementFrameBudget);
}

// #19: only the same actor's normal and rotation-only authoritative updates;
// retain the original native tick and exclude teleport/vehicle/reset paths.
[[nodiscard]] inline bool ProjectP2225SelfMoveToP120Pre662(
    std::uint32_t protocol, std::string_view body, std::uint64_t playerRuntimeId, std::string& output) {
    return detail::P120Pre662Profile(protocol) &&
        detail::ProjectP120SelfMoveWithoutTeleport(body, playerRuntimeId, output);
}

// #40: 649 and earlier have just actor and velocity. Validate the whole
// 2225 body, then remove only the tick absent in these target codecs.
[[nodiscard]] inline bool ProjectP2225SelfMotionToP120Pre662(
    std::uint32_t protocol, std::string_view body, std::uint64_t playerRuntimeId, std::string& output) {
    if (!detail::P120Pre662Profile(protocol) || playerRuntimeId == 0 || body.size() > 32) return false;
    detail::PlayerAuthInputCursor cursor(body);
    if (cursor.var64() != playerRuntimeId || !cursor.floats(3)) return false;
    const auto tickOffset = cursor.offset();
    if (!cursor.var64() || !cursor.end()) return false;
    output.assign(body.substr(0, tickOffset));
    return true;
}

// #161: the verified player-only legacy body has no discriminator. Native
// position/delta, grounded and original tick are never synthesized.
[[nodiscard]] inline bool ProjectP2225PlayerCorrectionToP120Pre662(
    std::uint32_t protocol, std::string_view body, std::string& output) {
    if (!HasP120Pre662ProvenPlayerCorrection(protocol)) return false;
    const auto correction = detail::ReadP2225PlainPlayerCorrection(body);
    if (!correction) return false;
    std::string converted(correction->positionAndDelta);
    converted.append(correction->groundedAndTick);
    output.swap(converted);
    return true;
}

// #113 is identical in these codecs: a canonical primary-subclient frame
// containing only the actual announced VarUInt64 actor runtime. The return
// value is not evidence that BDS ran its initialization handler.
[[nodiscard]] inline bool IsP120Pre662InitialisedFrame(
    std::uint32_t protocol, std::string_view frame, std::uint64_t playerRuntimeId,
    bool nativePlayerSpawnSent, bool alreadyForwarded) {
    if (!detail::P120Pre662Profile(protocol) || playerRuntimeId == 0 ||
        !nativePlayerSpawnSent || alreadyForwarded || frame.size() > 11)
        return false;
    BootstrapControlFrame control;
    return InspectBootstrapControlFrame(frame, control) == BootstrapControlStatus::kValidated &&
        control.header == 113 && control.packet_id == 113 && control.player_runtime_id == playerRuntimeId;
}

} // namespace magicstar::packet_adapters
