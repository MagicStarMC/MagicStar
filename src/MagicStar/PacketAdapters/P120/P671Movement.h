#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225PlayerAuthInput.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"

#include <numbers>

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP671SelfMovePacketId = 19;
inline constexpr std::uint32_t kP671MovementInputPacketId = 144;
inline constexpr std::uint32_t kP671PredictionCorrectionPacketId = 161;
inline constexpr std::size_t kP671MovementFrameBudget = 128;

namespace p671_movement {
constexpr std::uint64_t Flag(unsigned id) { return std::uint64_t{1} << id; }
constexpr auto kUp = Flag(10);
constexpr auto kDown = Flag(11);
constexpr auto kLeft = Flag(12);
constexpr auto kRight = Flag(13);
constexpr auto kClientAckServerData = Flag(44);
constexpr auto kDirections = kUp | kDown | kLeft | kRight;
constexpr auto kNorthJump = Flag(2); // Removed in later Bedrock; redundant only in the reviewed case.
constexpr auto kJumpDown = Flag(3);
constexpr auto kJumping = Flag(6);
constexpr auto kStartJumping = Flag(31);
constexpr auto kWantUp = Flag(16);
constexpr auto kJump = kNorthJump | kJumpDown | kJumping | kStartJumping | kWantUp;
constexpr auto kSneaking = Flag(8);
constexpr auto kSneakDown = Flag(9);
constexpr auto kWantDown = Flag(17);
constexpr auto kSneakToggleDown = Flag(23);
constexpr auto kPersistSneak = Flag(24); // Ordinary touch reports it even while standing.
constexpr auto kStartSneaking = Flag(27);
constexpr auto kStopSneaking = Flag(28);
constexpr auto kSneakEdges = kStartSneaking | kStopSneaking;
constexpr auto kSneak = kSneaking | kSneakDown | kWantDown | kSneakToggleDown | kSneakEdges;

inline float ReadFloat(std::string_view validated, std::size_t offset) {
    return std::bit_cast<float>(wire::little32(validated.substr(offset, sizeof(float))));
}

inline void AppendFloat(std::string& target, double value) {
    const auto bits = std::bit_cast<std::uint32_t>(static_cast<float>(value));
    for (unsigned i = 0; i < 4; ++i) target.push_back(static_cast<char>((bits >> (i * 8)) & 0xffU));
}
} // namespace p671_movement

namespace detail {

// The reviewed plain non-reality slice agrees independently for 662 and
// 671. The identical envelope does not extend to optional actions or
// vehicles. Each caller supplies the exact historical frame ID and budget.
[[nodiscard]] inline PlayerAuthInputConversionStatus ProjectP120LegacyPlainMovementToP2225(
    std::string_view frame, std::string& target, std::uint32_t packetId, std::size_t frameBudget) {
    using Status = PlayerAuthInputConversionStatus;
    using namespace p671_movement;
    if (frame.size() > frameBudget) return Status::TooLarge;
    std::size_t headerEnd = 0;
    if (wire::readVarUInt<std::uint32_t>(frame, headerEnd) != packetId)
        return Status::Malformed; // Includes sub-clients and noncanonical headers.
    const auto body = frame.substr(headerEnd);
    detail::PlayerAuthInputCursor cursor(body);
    if (!cursor.floats(8)) return Status::Malformed;
    const auto prefixEnd = cursor.offset();
    const auto flags = cursor.var64();
    const auto inputMode = cursor.var32();
    const auto playMode = cursor.var32();
    const auto interaction = cursor.var32();
    if (!flags || !inputMode || !playMode || !interaction) return Status::Malformed;
    if (*inputMode == 0 || *inputMode > 3 || *playMode != 0 || *interaction > 2) return Status::Unsupported;
    const bool touch = *inputMode == 2;
    const bool classicTouch = touch && *interaction == 2;
    const bool digital = *inputMode == 1 || classicTouch;
    const auto allowed = kClientAckServerData | (touch ? kPersistSneak : 0) |
        (digital ? kDirections | kJump | kSneak : 0);
    if ((*flags & ~allowed) || ((*flags & kSneakToggleDown) && !classicTouch)) return Status::Unsupported;

    const auto tickStart = cursor.offset();
    if (!cursor.var64() || !cursor.floats(3)) return Status::Malformed;
    const auto analogStart = cursor.offset();
    if (!cursor.floats(2) || !cursor.end()) return Status::Malformed;

    // No inferred command or permission state. Out-of-profile input is not
    // rewritten into an idle/disconnected client's movement.
    const auto direction = *flags & kDirections;
    const auto jump = *flags & kJump;
    const auto sneak = *flags & kSneak;
    if (std::popcount(direction) > 1 || (sneak && (direction || jump)) ||
        (sneak & kSneakEdges) == kSneakEdges) return Status::Unsupported;
    if ((jump & kNorthJump) && (jump & (kJumpDown | kJumping)) != (kJumpDown | kJumping))
        return Status::Unsupported;
    if ((jump & kWantUp) && !(jump & (kJumpDown | kJumping | kStartJumping)))
        return Status::Unsupported;
    if ((sneak & kWantDown) && !(sneak & (kSneaking | kSneakDown | kStartSneaking)))
        return Status::Unsupported;

    const auto x = ReadFloat(body, 5 * sizeof(float));
    const auto z = ReadFloat(body, 6 * sizeof(float));
    const auto analogX = ReadFloat(body, analogStart);
    const auto analogZ = ReadFloat(body, analogStart + sizeof(float));
    // The device's original signed digital axis is the value we preserve:
    // the flags establish the axis, not a replacement coordinate convention.
    const bool lateral = direction == kLeft || direction == kRight;
    const auto expectedZ = direction == kDown ? -1.0F : direction == kUp ? 1.0F : 0.0F;
    if ((lateral ? std::abs(x) != 1.0F : x != 0.0F) || z != expectedZ ||
        !((analogX == 0 && analogZ == 0) || (analogX == x && analogZ == z)))
        return Status::Unsupported;

    const auto pitch = ReadFloat(body, 0);
    if (pitch < -90.0F || pitch > 90.0F) return Status::Unsupported;
    const auto yaw = ReadFloat(body, sizeof(float));
    constexpr auto radians = std::numbers::pi_v<double> / 180.0;
    const auto p = static_cast<double>(pitch) * radians;
    const auto y = std::remainder(static_cast<double>(yaw), 360.0) * radians;
    const auto h = std::cos(p);

    std::string converted;
    converted.reserve(96);
    converted.append(frame.substr(0, headerEnd + prefixEnd));
    const auto forwarded = *flags & ~kNorthJump; // Already carried by both surviving jump bits.
    wire::appendVarUInt32(converted, static_cast<std::uint32_t>(std::popcount(forwarded)));
    for (auto remaining = forwarded; remaining; remaining &= remaining - 1) {
        wire::appendVarUInt32(converted, 2U * static_cast<std::uint32_t>(std::countr_zero(remaining)));
    }
    wire::appendVarUInt32(converted, *inputMode);
    wire::appendVarUInt32(converted, *playMode);
    wire::appendVarUInt32(converted, 2 * *interaction); // Modern signed ZigZag.
    converted.append(body.substr(0, 2 * sizeof(float))); // Non-VR interact view angles.
    converted.append(body.substr(tickStart, analogStart - tickStart));
    converted.append(5, '\0'); // No transaction, stack request, block action or vehicle data.
    converted.append(body.substr(analogStart)); // Preserve old analogue inputs exactly.
    AppendFloat(converted, -h * std::sin(y));
    AppendFloat(converted, -std::sin(p));
    AppendFloat(converted, h * std::cos(y));
    converted.append(body.substr(5 * sizeof(float), 2 * sizeof(float))); // Proven digital raw axis.
    target.swap(converted);
    return Status::Converted;
}

// The two verified older layouts share the fixed position/rotation prefix
// and the implicit teleport tail. Only handle ordinary position/head updates for
// the player already announced on this connection; teleports and reset/respawn
// require a complete native/client state transition, not just a new body.
[[nodiscard]] inline bool ProjectP120SelfMoveWithoutTeleport(
    std::string_view body, std::uint64_t playerRuntimeId, std::string& target) {
    if (!playerRuntimeId || body.size() > 48) return false;
    const auto layout = validateP2225MovePlayerBody(body);
    if (!layout || layout->hasTeleport || (layout->mode != 0 && layout->mode != 3)) return false;
    std::size_t at = 0;
    if (wire::readVarUInt<std::uint64_t>(body, at) != playerRuntimeId) return false;
    at += 6 * sizeof(float) + 2; // Position, rotation, mode and grounded.
    if (wire::readVarUInt<std::uint64_t>(body, at) != 0 || at != layout->presenceOffset) return false;
    std::string projected(body.substr(0, at));
    projected.append(body.substr(at + 1)); // Remove only the proven absent teleport flag.
    target.swap(projected);
    return true;
}

struct P120OrdinaryPlayerCorrectionView {
    std::string_view positionAndDelta;
    std::string_view groundedAndTick;
};

// Validate native 2225 Player type before dropping only empty vehicle data.
// 662 and 671 use different positions for the verified old prediction byte.
[[nodiscard]] inline std::optional<P120OrdinaryPlayerCorrectionView>
ReadP2225PlainPlayerCorrection(std::string_view body) {
    if (body.empty() || body.size() > 45 || body.front() != 0) return std::nullopt;
    detail::PlayerAuthInputCursor cursor(body.substr(1));
    if (!cursor.floats(6)) return std::nullopt;
    const auto rotation = 1 + cursor.offset();
    if (!cursor.floats(2) || p671_movement::ReadFloat(body, rotation) != 0 ||
        p671_movement::ReadFloat(body, rotation + sizeof(float)) != 0) return std::nullopt;
    if (cursor.presence() != false) return std::nullopt;
    const auto ground = 1 + cursor.offset();
    if (!cursor.presence() || !cursor.var64() || !cursor.end()) return std::nullopt;
    return P120OrdinaryPlayerCorrectionView{body.substr(1, rotation - 1), body.substr(ground)};
}

} // namespace detail

[[nodiscard]] inline PlayerAuthInputConversionStatus ProjectP671OrdinaryMovementToP2225(
    std::string_view frame, std::string& target) {
    return detail::ProjectP120LegacyPlainMovementToP2225(
        frame, target, kP671MovementInputPacketId, kP671MovementFrameBudget);
}

[[nodiscard]] inline bool ProjectP2225SelfMoveToP671(
    std::string_view body, std::uint64_t playerRuntimeId, std::string& target) {
    return detail::ProjectP120SelfMoveWithoutTeleport(body, playerRuntimeId, target);
}

// 671 expects the Player discriminator before position and delta.
[[nodiscard]] inline bool ProjectP2225PlayerCorrectionToP671(std::string_view body, std::string& target) {
    const auto correction = detail::ReadP2225PlainPlayerCorrection(body);
    if (!correction) return false;
    std::string converted(1, '\0');
    converted.append(correction->positionAndDelta);
    converted.append(correction->groundedAndTick);
    target.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
