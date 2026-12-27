#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P1001/P1001InventoryTransaction.h"

#include <array>
#include <bit>
#include <cmath>
#include <numbers>

namespace magicstar::packet_adapters {

inline constexpr std::size_t kPlayerAuthInputFrameBudget = 1024 * 1024;
inline constexpr std::uint32_t kP2225PlayerBlockActionLimit = 100;
// OmitFrame is reserved for complete movement ticks that cannot be represented.
// Unsupported may also come from an unparsed item or action payload.
enum class PlayerAuthInputConversionStatus { Converted, Malformed, Unsupported, TooLarge, OmitFrame };
enum class PlayerMovementInputStatus { Valid, Unsupported, Malformed };

enum class LegacyPlayerAuthInputLayout { Modern, P748, P729, P712, P685 };

struct P2225OrdinaryPlayerAuthInputLayout {
    std::array<bool, 66> flags{};
    std::uint32_t flagsCount = 0;
    std::uint32_t interactionModel = 0;
    std::uint32_t inputMode = 0;
    std::uint32_t playMode = 0;
    std::uint64_t clientTick = 0;
};

namespace detail {
[[nodiscard]] constexpr bool isP2225ClientMode(
    std::uint32_t input, std::uint32_t play, std::uint32_t interaction
) {
    // The factory emits sentinel values and the native reader rejects deprecated modes.
    return input <= 3 && (play <= 2 || play == 7) && interaction <= 2;
}

class PlayerAuthInputCursor {
public:
    explicit PlayerAuthInputCursor(std::string_view bytes) : mBytes(bytes) {}
    bool floats(unsigned count) {
        for (unsigned index = 0; index < count; ++index) {
            if (mBytes.size() - mOffset < 4
                || !std::isfinite(std::bit_cast<float>(wire::little32(mBytes.substr(mOffset, 4))))) { return false; }
            mOffset += 4;
        }
        return true;
    }
    std::optional<std::uint32_t> var32() { return wire::readVarUInt<std::uint32_t>(mBytes, mOffset); }
    std::optional<std::uint64_t> var64() { return wire::readVarUInt<std::uint64_t>(mBytes, mOffset); }
    std::optional<bool> presence() {
        if (mOffset == mBytes.size()) { return std::nullopt; }
        auto value = static_cast<std::uint8_t>(mBytes[mOffset++]);
        return value <= 1 ? std::optional<bool>{value != 0} : std::nullopt;
    }
    std::size_t offset() const { return mOffset; }
    bool end() const { return mOffset == mBytes.size(); }
    bool advance(std::size_t count) {
        if (count > mBytes.size() - mOffset) { return false; }
        mOffset += count;
        return true;
    }
    std::optional<std::string_view> legacyFlags() { return wire::readBitset<65>(mBytes, mOffset); }
private:
    std::string_view mBytes;
    std::size_t mOffset = 0;
};
[[nodiscard]] inline std::optional<P2225OrdinaryPlayerAuthInputLayout>
readPlayerAuthInputPrefix(PlayerAuthInputCursor& cursor) {
    P2225OrdinaryPlayerAuthInputLayout layout;
    if (!cursor.floats(8)) { return std::nullopt; }
    auto count = cursor.var32();
    if (!count || *count > layout.flags.size()) { return std::nullopt; }
    layout.flagsCount = *count;
    for (std::uint32_t index = 0; index < *count; ++index) {
        auto encoded = cursor.var32();
        if (!encoded || (*encoded & 1U) != 0 || *encoded / 2 >= layout.flags.size()
            || layout.flags[*encoded / 2]) { return std::nullopt; }
        layout.flags[*encoded / 2] = true;
    }
    auto inputMode = cursor.var32();
    auto playMode = cursor.var32();
    auto interactionModel = cursor.var32();
    if (!inputMode || !playMode || *playMode > 8
        || !interactionModel || (*interactionModel & 1U) != 0 || *interactionModel > 6
        || !cursor.floats(2)) { return std::nullopt; }
    const auto clientTick = cursor.var64();
    if (!clientTick || !cursor.floats(3)) return std::nullopt;
    layout.clientTick = *clientTick;
    // The native factory emits Count(3). Retain that sentinel for its guard;
    // actual legacy clients are restricted to models 0..2 by the converter.
    layout.interactionModel = *interactionModel / 2;
    layout.inputMode = *inputMode;
    layout.playMode = *playMode;
    return layout;
}

[[nodiscard]] inline std::optional<P2225OrdinaryPlayerAuthInputLayout>
readP2225PlayerAuthInputPrefix(PlayerAuthInputCursor& cursor) {
    auto layout = readPlayerAuthInputPrefix(cursor);
    if (layout && layout->inputMode > 4) return std::nullopt;
    return layout;
}

[[nodiscard]] inline bool readP2225PlayerAuthInputTail(PlayerAuthInputCursor& cursor) {
    auto rotation = cursor.presence();
    if (!rotation || (*rotation && !cursor.floats(2))) { return false; }
    auto vehicle = cursor.presence();
    return vehicle && (!*vehicle || cursor.var64()) && cursor.floats(7) && cursor.end();
}

[[nodiscard]] inline PlayerMovementInputStatus readP2225PlayerBlockActions(
    PlayerAuthInputCursor& cursor, const P2225OrdinaryPlayerAuthInputLayout& layout
) {
    using Status = PlayerMovementInputStatus;
    auto block_actions = cursor.presence();
    if (!block_actions) return Status::Malformed;
    if (!*block_actions) return Status::Valid;
    auto count = cursor.var32();
    if (!count || *count > kP2225PlayerBlockActionLimit) return Status::Malformed;
    bool supported = layout.flags[35];
    for (std::uint32_t index = 0; index < *count; ++index) {
        auto action = cursor.var32();
        if (!action) return Status::Malformed;
        // Start, abort, stop, crack, predict and continue are signed VarInts.
        if (*action != 0 && *action != 2 && *action != 4 &&
            *action != 36 && *action != 52 && *action != 54) {
            supported = false;
        }
        for (unsigned field = 0; field < 4; ++field) {
            if (!cursor.var32()) return Status::Malformed;
        }
    }
    return supported ? Status::Valid : Status::Unsupported;
}

[[nodiscard]] inline PlayerMovementInputStatus inspectPlayerMovementInputFields(
    PlayerAuthInputCursor& cursor, const P2225OrdinaryPlayerAuthInputLayout& layout
) {
    using Status = PlayerMovementInputStatus;
    // Item interaction and item stack requests need the connection's item binding.
    for (unsigned inventory_field = 0; inventory_field < 2; ++inventory_field) {
        auto present = cursor.presence();
        if (!present) { return Status::Malformed; }
        if (*present) { return Status::Unsupported; }
    }
    const auto actions = readP2225PlayerBlockActions(cursor, layout);
    if (actions == Status::Malformed) return actions;
    if (!readP2225PlayerAuthInputTail(cursor)) { return Status::Malformed; }
    return actions;
}
} // namespace detail

[[nodiscard]] inline std::optional<P2225OrdinaryPlayerAuthInputLayout>
validateP2225OrdinaryPlayerAuthInputBody(std::string_view body) {
    if (body.size() > kPlayerAuthInputFrameBudget) { return std::nullopt; }
    detail::PlayerAuthInputCursor cursor(body);
    auto layout = detail::readP2225PlayerAuthInputPrefix(cursor);
    if (!layout) { return std::nullopt; }
    for (unsigned index = 0; index < 3; ++index) {
        auto present = cursor.presence();
        if (!present || *present) { return std::nullopt; }
    }
    if (!detail::readP2225PlayerAuthInputTail(cursor)) { return std::nullopt; }
    return layout;
}

[[nodiscard]] inline PlayerMovementInputStatus inspectP2225PlayerMovementInputBody(
    std::string_view body
) {
    using Status = PlayerMovementInputStatus;
    if (body.size() > kPlayerAuthInputFrameBudget) { return Status::Malformed; }
    detail::PlayerAuthInputCursor cursor(body);
    auto layout = detail::readP2225PlayerAuthInputPrefix(cursor);
    if (!layout) { return Status::Malformed; }
    if (!detail::isP2225ClientMode(layout->inputMode, layout->playMode, layout->interactionModel))
        return Status::Unsupported;
    return detail::inspectPlayerMovementInputFields(cursor, *layout);
}

template <LegacyPlayerAuthInputLayout Layout = LegacyPlayerAuthInputLayout::Modern,
          typename InteractionPrefix, typename StackRequestPrefix>
[[nodiscard]] inline PlayerAuthInputConversionStatus convertLegacyPlayerAuthInputToP2225(
    std::string_view frame, std::string& output,
    InteractionPrefix interactionPrefix, StackRequestPrefix stackRequestPrefix
) {
    using Status = PlayerAuthInputConversionStatus;
    if (frame.size() > kPlayerAuthInputFrameBudget) { return Status::TooLarge; }
    std::size_t headerSize = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, headerSize);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 144) { return Status::Malformed; }
    auto body = frame.substr(headerSize);
    detail::PlayerAuthInputCursor cursor(body);
    if (!cursor.floats(8)) { return Status::Malformed; }
    auto flagsStart = cursor.offset();
    std::array<bool, 65> flags{};
    if constexpr (Layout == LegacyPlayerAuthInputLayout::Modern) {
        auto bits = cursor.legacyFlags();
        if (!bits) { return Status::Malformed; }
        for (unsigned index = 0; index < flags.size(); ++index) {
            flags[index] = index / 7 < bits->size()
                && (static_cast<std::uint8_t>((*bits)[index / 7]) & (1U << (index % 7))) != 0;
        }
    } else {
        constexpr unsigned flagLimit = Layout == LegacyPlayerAuthInputLayout::P748 ? 57
            : Layout == LegacyPlayerAuthInputLayout::P729 ? 53 : 49;
        const auto mask = cursor.var64();
        if (!mask) { return Status::Malformed; }
        if (*mask >> flagLimit) { return Status::Unsupported; }
        // 766 inserted StartUsingItem before the four flags introduced in 748.
        for (unsigned index = 0; index < flagLimit; ++index) {
            flags[index + (index >= 53 ? 1 : 0)] = (*mask & (1ULL << index)) != 0;
        }
    }
    auto modesStart = cursor.offset();
    auto inputMode = cursor.var32();
    auto playMode = cursor.var32();
    auto interactionStart = cursor.offset();
    auto interactionModel = cursor.var32();
    auto interactionEnd = cursor.offset();
    if (!inputMode || *inputMode < 1 || *inputMode > 4 || !playMode || *playMode > 8
        || !interactionModel || *interactionModel > 2) { return Status::Malformed; }
    bool omitFrame = !detail::isP2225ClientMode(*inputMode, *playMode, *interactionModel);
    constexpr bool hasInteractAngles = Layout == LegacyPlayerAuthInputLayout::Modern
        || Layout == LegacyPlayerAuthInputLayout::P748;
    if constexpr (hasInteractAngles) {
        if (!cursor.floats(2)) { return Status::Malformed; }
    } else if (*playMode == 4) {
        // The old Reality gaze vector has no verified native interaction-angle mapping.
        if (!cursor.floats(3)) { return Status::Malformed; }
    }
    if (!cursor.var64() || !cursor.floats(3)) { return Status::Malformed; }
    auto deltaEnd = cursor.offset();
    std::string interaction;
    std::string stackRequest;
    if (flags[34]) {
        std::size_t consumed = 0;
        auto status = interactionPrefix(body.substr(cursor.offset()), consumed, interaction);
        if (status != P2225InventoryConversionStatus::Converted) { return static_cast<Status>(status); }
        if (!cursor.advance(consumed)) { return Status::Malformed; }
    }
    if (flags[36]) {
        std::size_t consumed = 0;
        auto status = stackRequestPrefix(body.substr(cursor.offset()), consumed, stackRequest);
        if (status != ItemStackRequestConversionStatus::Converted) { return static_cast<Status>(status); }
        if (!cursor.advance(consumed)) { return Status::Malformed; }
    }
    std::string_view vehicleRotation;
    std::string_view vehicleId;
    auto readVehicle = [&] {
        if (!flags[45]) { return true; }
        const auto rotationStart = cursor.offset();
        if (!cursor.floats(2)) { return false; }
        const auto vehicleStart = cursor.offset();
        if (!cursor.var64()) { return false; }
        vehicleRotation = body.substr(rotationStart, vehicleStart - rotationStart);
        vehicleId = body.substr(vehicleStart, cursor.offset() - vehicleStart);
        return true;
    };
    if constexpr (Layout == LegacyPlayerAuthInputLayout::P685) {
        if (!readVehicle()) { return Status::Malformed; }
    }
    std::string blockActions;
    if (flags[35]) {
        auto count = cursor.var32();
        if (!count || (*count & 1U) != 0) { return Status::Malformed; }
        auto actionCount = *count >> 1;
        if (actionCount > kP2225PlayerBlockActionLimit) { return Status::TooLarge; }
        wire::appendVarUInt32(blockActions, actionCount);
        std::uint32_t omittedStops = 0;
        std::string_view breakTarget;
        bool ambiguous = false;
        for (std::uint32_t index = 0; index < actionCount; ++index) {
            auto start = cursor.offset();
            auto action = cursor.var32();
            if (!action) { return Status::Malformed; }
            // Legacy StopBreak omits the target. Bind it only to a single
            // unambiguous block and face in this frame, never to prior ticks.
            if (*action == 4) {
                if (actionCount == 1) {
                    // A solitary stop has no native target. Keep independent
                    // item and movement input, including the rest of this tick.
                    flags[35] = false;
                    blockActions.clear();
                    continue;
                }
                if (breakTarget.empty() || ambiguous) {
                    // Early clients may send AbortBreak and a positionless stop
                    // together. Keep the explicit abort and the movement tick.
                    if constexpr (Layout == LegacyPlayerAuthInputLayout::P685) {
                        ++omittedStops;
                        breakTarget = {};
                        ambiguous = false;
                    } else {
                        omitFrame = true;
                    }
                    continue;
                }
                blockActions.push_back('\4');
                blockActions.append(breakTarget);
                breakTarget = {};
                continue;
            }
            if (*action != 0 && *action != 2 && *action != 36 && *action != 52 && *action != 54) {
                return Status::Unsupported;
            }
            const auto targetStart = cursor.offset();
            for (unsigned field = 0; field < 4; ++field) {
                if (!cursor.var32()) { return Status::Malformed; }
            }
            if (*action == 2) { // AbortBreak ends the active dig.
                breakTarget = {};
                ambiguous = false;
            } else {
                const auto target = body.substr(targetStart, cursor.offset() - targetStart);
                if (!breakTarget.empty() && breakTarget != target) ambiguous = true;
                breakTarget = target;
            }
            blockActions.append(body.substr(start, cursor.offset() - start));
        }
        if (omittedStops) {
            static_assert(kP2225PlayerBlockActionLimit < 128);
            blockActions.front() = static_cast<char>(actionCount - omittedStops);
            if (actionCount == omittedStops) {
                flags[35] = false;
                blockActions.clear();
            }
        }
    }
    if constexpr (Layout != LegacyPlayerAuthInputLayout::P685) {
        if (!readVehicle()) { return Status::Malformed; }
    }
    auto tailStart = cursor.offset();
    constexpr unsigned tailFloats = Layout == LegacyPlayerAuthInputLayout::Modern ? 7
        : Layout == LegacyPlayerAuthInputLayout::P748 ? 5 : 2;
    if (!cursor.floats(tailFloats) || !cursor.end()) { return Status::Malformed; }
    if (omitFrame) return Status::OmitFrame;
    std::uint32_t flagCount = 0;
    std::size_t encodedFlagBytes = 0;
    for (unsigned index = 0; index < flags.size(); ++index) {
        flagCount += flags[index] ? 1U : 0U;
        if (flags[index]) { encodedFlagBytes += index < 64 ? 1U : 2U; }
    }
    // Count, model and five presence bytes fit in seven bytes. Early layouts also lack camera fields.
    const auto targetSize = headerSize + flagsStart + encodedFlagBytes + 7
        + (interactionStart - modesStart) + (hasInteractAngles ? 0 : 8) + (deltaEnd - interactionEnd)
        + interaction.size() + stackRequest.size() + blockActions.size()
        + vehicleRotation.size() + vehicleId.size() + 28;
    if (targetSize > kPlayerAuthInputFrameBudget) { return Status::TooLarge; }
    std::string converted(frame.substr(0, headerSize));
    converted.reserve(targetSize);
    converted.append(body.substr(0, flagsStart));
    wire::appendVarUInt32(converted, flagCount);
    for (std::uint32_t index = 0; index < flags.size(); ++index) {
        if (flags[index]) { wire::appendVarUInt32(converted, index << 1); }
    }
    converted.append(body.substr(modesStart, interactionStart - modesStart));
    wire::appendVarUInt32(converted, *interactionModel << 1);
    if constexpr (!hasInteractAngles) { converted.append(body.substr(0, 8)); }
    converted.append(body.substr(interactionEnd, deltaEnd - interactionEnd));
    converted.push_back(flags[34] ? '\x01' : '\0');
    converted.append(interaction);
    converted.push_back(flags[36] ? '\x01' : '\0');
    converted.append(stackRequest);
    converted.push_back(flags[35] ? '\x01' : '\0');
    converted.append(blockActions);
    converted.push_back(flags[45] ? '\x01' : '\0');
    converted.append(vehicleRotation);
    converted.push_back(flags[45] ? '\x01' : '\0');
    converted.append(vehicleId);
    converted.append(body.substr(tailStart));
    if constexpr (tailFloats == 2) {
        // Early clients supply pitch and yaw but no crosshair direction.
        constexpr double radians = std::numbers::pi / 180.0;
        const auto pitch = std::bit_cast<float>(wire::little32(body.substr(0, 4))) * radians;
        const auto yaw = std::remainder(std::bit_cast<float>(wire::little32(body.substr(4, 4))), 360.0) * radians;
        const auto horizontal = std::cos(pitch);
        for (float component : {float(-horizontal * std::sin(yaw)), float(-std::sin(pitch)),
                                float(horizontal * std::cos(yaw))}) {
            const auto bits = std::bit_cast<std::uint32_t>(component);
            for (unsigned shift = 0; shift < 32; shift += 8)
                converted.push_back(static_cast<char>(bits >> shift));
        }
    }
    if constexpr (tailFloats < 7) { converted.append(body.substr(20, 8)); }
    if (converted.size() > kPlayerAuthInputFrameBudget) { return Status::TooLarge; }
    output.swap(converted);
    return Status::Converted;
}

[[nodiscard]] inline PlayerAuthInputConversionStatus convertP1001PlayerAuthInputToP2225(
    std::string_view frame, std::string& output, P1001TransactionResolvers const& resolve = {}
) {
    return convertLegacyPlayerAuthInputToP2225(frame, output,
        [&](std::string_view bytes, std::size_t& consumed, std::string& nested) {
            return convertP1001ItemInteractionPrefixToP2225(bytes, consumed, nested, resolve);
        },
        [&](std::string_view bytes, std::size_t& consumed, std::string& nested) {
            return convertP1001SingleItemStackRequestPrefixToP2225(bytes, consumed, nested, resolve.item);
        });
}

} // namespace magicstar::packet_adapters
