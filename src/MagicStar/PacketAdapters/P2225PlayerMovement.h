#pragma once

#include "MagicStar/PacketAdapters/PacketWire.h"

#include <bit>
#include <cmath>

namespace magicstar::packet_adapters {

enum class PlayerMovementConversionStatus { Converted, Malformed, Unsupported, TooLarge };
inline constexpr std::size_t kPlayerMovementByteBudget = 1024;

struct P2225MovePlayerLayout {
    std::size_t presenceOffset = 0;
    std::uint8_t mode = 0;
    bool hasTeleport = false;
};

namespace detail {
class PlayerMovementCursor {
public:
    explicit PlayerMovementCursor(std::string_view bytes) : mBytes(bytes) {}
    bool var64() { return wire::readVarUInt<std::uint64_t>(mBytes, mOffset).has_value(); }
    bool floats() {
        for (unsigned index = 0; index < 6; ++index) {
            if (mBytes.size() - mOffset < 4
                || !std::isfinite(std::bit_cast<float>(wire::little32(mBytes.substr(mOffset, 4))))) { return false; }
            mOffset += 4;
        }
        return true;
    }
    std::optional<std::uint8_t> byte() {
        if (mOffset == mBytes.size()) { return std::nullopt; }
        return static_cast<std::uint8_t>(mBytes[mOffset++]);
    }
    std::optional<bool> boolean() {
        auto value = byte();
        if (!value || *value > 1) { return std::nullopt; }
        return *value != 0;
    }
    bool teleportFields() {
        if (mBytes.size() - mOffset < 8) { return false; }
        // Both fixed int32 fields remain opaque: native BDS owns their semantics.
        mOffset += 8;
        return true;
    }
    std::optional<std::uint8_t> prefix() {
        if (!var64() || !floats()) { return std::nullopt; }
        auto mode = byte();
        if (!mode || *mode > 3 || !boolean() || !var64()) { return std::nullopt; }
        return mode;
    }
    std::size_t offset() const { return mOffset; }
    bool finished() const { return mOffset == mBytes.size(); }
private:
    std::string_view mBytes;
    std::size_t mOffset = 0;
};

inline PlayerMovementConversionStatus inspectP2225MovePlayerBody(
    std::string_view body, P2225MovePlayerLayout& layout
) {
    using Status = PlayerMovementConversionStatus;
    if (body.size() > kPlayerMovementByteBudget) { return Status::TooLarge; }
    PlayerMovementCursor cursor(body);
    auto mode = cursor.prefix();
    if (!mode) { return Status::Malformed; }
    auto presenceOffset = cursor.offset();
    auto present = cursor.boolean();
    if (!present || (*present && !cursor.teleportFields()) || !cursor.var64() || !cursor.finished()) {
        return Status::Malformed;
    }
    // Legacy mode-conditioned fields cannot represent any other optional shape.
    if (*present != (*mode == 2)) { return Status::Unsupported; }
    layout = {presenceOffset, *mode, *present};
    return Status::Converted;
}
} // namespace detail

[[nodiscard]] inline std::optional<P2225MovePlayerLayout> validateP2225MovePlayerBody(std::string_view body) {
    P2225MovePlayerLayout layout;
    if (detail::inspectP2225MovePlayerBody(body, layout) != PlayerMovementConversionStatus::Converted) {
        return std::nullopt;
    }
    return layout;
}

[[nodiscard]] inline PlayerMovementConversionStatus convertP2225MovePlayerToP1001(
    std::string_view body, std::string& output
) {
    P2225MovePlayerLayout layout;
    auto status = detail::inspectP2225MovePlayerBody(body, layout);
    if (status != PlayerMovementConversionStatus::Converted) { return status; }
    std::string converted(body.substr(0, layout.presenceOffset));
    converted.append(body.substr(layout.presenceOffset + 1));
    output.swap(converted);
    return PlayerMovementConversionStatus::Converted;
}

[[nodiscard]] inline PlayerMovementConversionStatus convertP2225MoveActorDeltaToP1001(
    std::string_view body, std::string& output
) {
    using Status = PlayerMovementConversionStatus;
    if (body.size() > kPlayerMovementByteBudget) { return Status::TooLarge; }
    std::size_t offset = 0;
    if (!wire::readVarUInt<std::uint64_t>(body, offset)) { return Status::Malformed; }
    auto runtimeSize = offset;
    auto boolean = [&]() -> std::optional<bool> {
        if (offset == body.size()) { return std::nullopt; }
        auto value = static_cast<std::uint8_t>(body[offset++]);
        if (value > 1) { return std::nullopt; }
        return value != 0;
    };
    std::uint16_t flags = 0;
    std::string values;
    for (unsigned index = 0; index < 6; ++index) {
        auto present = boolean();
        if (!present) { return Status::Malformed; }
        if (!*present) { continue; }
        auto width = index < 3 ? 4U : 1U;
        if (body.size() - offset < width) { return Status::Malformed; }
        auto value = body.substr(offset, width);
        if (index < 3 && !std::isfinite(std::bit_cast<float>(wire::little32(value)))) {
            return Status::Malformed;
        }
        flags |= static_cast<std::uint16_t>(1U << index);
        values.append(value);
        offset += width;
    }
    for (unsigned index = 0; index < 3; ++index) {
        auto enabled = boolean();
        if (!enabled) { return Status::Malformed; }
        if (*enabled) { flags |= static_cast<std::uint16_t>(0x40U << index); }
    }
    auto forceCompletion = boolean();
    if (!forceCompletion || !wire::readVarUInt<std::uint64_t>(body, offset) || offset != body.size()) {
        return Status::Malformed;
    }
    if (*forceCompletion) { return Status::Unsupported; }
    // P1001 uses its own interpolation: discarding ticks does not preserve P2225 timing semantics.
    std::string converted(body.substr(0, runtimeSize));
    converted.push_back(static_cast<char>(flags & 0xffU));
    converted.push_back(static_cast<char>(flags >> 8));
    converted.append(values);
    output.swap(converted);
    return Status::Converted;
}

[[nodiscard]] inline PlayerMovementConversionStatus convertP1001MovePlayerBodyToP2225(
    std::string_view body, std::string& output
) {
    using Status = PlayerMovementConversionStatus;
    if (body.size() > kPlayerMovementByteBudget) { return Status::TooLarge; }
    detail::PlayerMovementCursor cursor(body);
    auto mode = cursor.prefix();
    if (!mode) { return Status::Malformed; }
    auto presenceOffset = cursor.offset();
    if ((*mode == 2 && !cursor.teleportFields()) || !cursor.var64() || !cursor.finished()) {
        return Status::Malformed;
    }
    if (body.size() == kPlayerMovementByteBudget) { return Status::TooLarge; }
    std::string converted(body.substr(0, presenceOffset));
    converted.push_back(*mode == 2 ? '\x01' : '\0');
    converted.append(body.substr(presenceOffset));
    output.swap(converted);
    return Status::Converted;
}

[[nodiscard]] inline PlayerMovementConversionStatus convertP1001MovePlayerFrameToP2225(
    std::string_view frame, std::string& output
) {
    using Status = PlayerMovementConversionStatus;
    if (frame.size() > kPlayerMovementByteBudget) { return Status::TooLarge; }
    std::size_t headerSize = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, headerSize);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 19) { return Status::Malformed; }
    std::string body;
    auto status = convertP1001MovePlayerBodyToP2225(frame.substr(headerSize), body);
    if (status != Status::Converted) { return status; }
    if (body.size() > kPlayerMovementByteBudget - headerSize) { return Status::TooLarge; }
    std::string converted(frame.substr(0, headerSize));
    converted.append(body);
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
