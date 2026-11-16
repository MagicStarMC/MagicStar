#pragma once

#include "MagicStar/PacketAdapters/P2225Inventory.h"

#include <cmath>

namespace magicstar::packet_adapters {

enum class SoundConversionStatus { Converted, Omitted, Malformed, Unsupported, TooLarge };
inline constexpr std::size_t kP2225SoundBodyBudget = 64U * 1024U;

namespace detail {
inline bool readFiniteSoundFloat(P2225InventoryCursor& cursor) {
    auto bytes = cursor.take(4);
    return bytes.size() == 4 && std::isfinite(std::bit_cast<float>(wire::little32(bytes)));
}
} // namespace detail

[[nodiscard]] inline SoundConversionStatus convertP2225PlaySoundToP1001(std::string_view body, std::string& output) {
    using Status = SoundConversionStatus;
    if (body.size() > kP2225SoundBodyBudget) { return Status::TooLarge; }
    detail::P2225InventoryCursor cursor(body);
    auto name = cursor.slice();
    if (!cursor.valid()) { return Status::Malformed; }
    if (name.empty() || name.size() > 4096 || name.find('\0') != std::string_view::npos) { return Status::Unsupported; }
    for (unsigned index = 0; index < 3; ++index) { (void)cursor.signed32(); }
    if (!detail::readFiniteSoundFloat(cursor) || !detail::readFiniteSoundFloat(cursor)) { return Status::Malformed; }
    auto prefix = cursor.offset();
    auto loops = cursor.signed32();
    (void)cursor.boolean();
    auto handleStart = cursor.offset();
    if (cursor.boolean()) { (void)cursor.take(8); }
    auto handle = cursor.since(handleStart);
    if (cursor.boolean() && !detail::readFiniteSoundFloat(cursor)) { return Status::Malformed; }
    if (!cursor.finished()) { return Status::Malformed; }
    if (loops < -1) { return Status::Unsupported; }
    // Old clients can play once from the beginning under their own listener range.
    // Keep the handle so native jukebox ejection can still stop that exact sound.
    std::string converted(body.substr(0, prefix));
    converted.append(handle);
    output.swap(converted);
    return Status::Converted;
}

[[nodiscard]] inline SoundConversionStatus convertP2225SoundUpdateToP1001(std::string_view body, std::string& output) {
    using Status = SoundConversionStatus;
    if (body.size() > kP2225SoundBodyBudget) { return Status::TooLarge; }
    detail::P2225InventoryCursor cursor(body);
    (void)cursor.take(8);
    auto type = cursor.var32();
    auto legacyType = cursor.byte();
    if (!cursor.valid()) { return Status::Malformed; }
    if (type > 6 || legacyType != type) { return Status::Unsupported; }
    auto floats = type == 3 ? 2U : type == 1 || type == 2 || type == 4 ? 1U : 0U;
    for (unsigned index = 0; index < floats; ++index) {
        if (!detail::readFiniteSoundFloat(cursor)) { return Status::Malformed; }
    }
    if (!cursor.finished()) { return Status::Malformed; }
    // p1001 only defines Stop. The other six controls have no legacy handle operation.
    if (type != 0) { return Status::Omitted; }
    std::string converted(body.substr(0, 8));
    converted.append("\x04Stop", 5);
    output.swap(converted);
    return Status::Converted;
}

[[nodiscard]] inline SoundConversionStatus validateP2225RecordStartedForP1001(std::string_view body) {
    using Status = SoundConversionStatus;
    if (body.size() > kP2225SoundBodyBudget) { return Status::TooLarge; }
    detail::P2225InventoryCursor cursor(body);
    for (unsigned index = 0; index < 3; ++index) { (void)cursor.signed32(); }
    (void)cursor.take(8);
    // Playback and handle identity already travel in PlaySound; this notification is new.
    return cursor.finished() ? Status::Omitted : Status::Malformed;
}

} // namespace magicstar::packet_adapters
