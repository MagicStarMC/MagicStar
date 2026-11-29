#pragma once

#include <array>
#include <limits>

#include "MagicStar/PacketAdapters/P924/P924Wire.h"
#include "MagicStar/PacketAdapters/P975/P975BlockActor.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P2225/P2225SoundReader.h"

namespace magicstar::packet_adapters {

[[nodiscard]] constexpr bool IsP944OnlyPacket(std::uint32_t id) {
    return id >= 340 && id <= 345;
}

namespace detail {

inline std::array<std::int32_t, 3> RewriteP924BlockPos(
    std::string_view body, StartGameCursor& cursor, std::string& output, std::size_t& copied) {
    const auto x = cursor.signed32();
    const auto yStart = cursor.offset();
    const auto y = cursor.signed32();
    if (!cursor.valid()) return {};
    output.append(body.substr(copied, yStart - copied));
    AppendP924BlockY(output, y);
    copied = cursor.offset();
    return {x, y, cursor.signed32()};
}

inline bool RewriteP924BlockPosForNative(std::string_view body, StartGameCursor& cursor,
                                        std::string& output, std::size_t& copied) {
    (void)cursor.signed32();
    const auto yStart = cursor.offset();
    const auto y = cursor.var32();
    if (!cursor.valid()) return false;
    output.append(body.substr(copied, yStart - copied));
    AppendSignedBlockY(output, y);
    copied = cursor.offset();
    (void)cursor.signed32();
    return cursor.valid();
}

} // namespace detail

[[nodiscard]] inline bool ConvertP924BlockActorToP2225(std::string_view body, std::string& output) {
    if (body.size() > 8U * 1024U * 1024U) return false;
    detail::StartGameCursor cursor(body);
    std::string source;
    std::size_t copied = 0;
    if (!detail::RewriteP924BlockPosForNative(body, cursor, source, copied)) return false;
    source.append(body.substr(copied));
    return ConvertP975BlockActorDataToP2225(source, output) == P975BlockActorStatus::kConverted;
}

[[nodiscard]] inline bool ConvertP924PlayerActionToP2225(
    std::string_view body, std::string& output, std::uint64_t runtime) {
    if (body.size() > 64) return false;
    detail::StartGameCursor cursor(body);
    cursor.var64();
    cursor.signed32();
    std::string converted;
    std::size_t copied = 0;
    if (!detail::RewriteP924BlockPosForNative(body, cursor, converted, copied) ||
        !detail::RewriteP924BlockPosForNative(body, cursor, converted, copied)) return false;
    converted.append(body.substr(copied));
    if (!ValidateP975PlayerRequest(36, converted, runtime)) return false;
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP2225PositionPacketToP924(
    std::uint32_t id, std::string_view body, std::string& output) {
    std::string source;
    if (id == 56) {
        if (ConvertP2225BlockActorDataToP975(body, source) != P975BlockActorStatus::kConverted) return false;
        body = source;
    } else if (id == 86) {
        detail::P2225PlaySoundView view;
        if (detail::ReadP2225PlaySound(body, view) != SoundConversionStatus::Converted) return false;
        body = view.prefix;
    } else if (body.size() > 64) {
        return false;
    }
    detail::StartGameCursor cursor(body);
    std::string converted;
    std::size_t copied = 0;
    auto position = [&] { return detail::RewriteP924BlockPos(body, cursor, converted, copied); };
    switch (id) {
    case 26: {
        position();
        const auto type = cursor.signed32();
        const auto extra = cursor.signed32();
        if (type != 1 || extra < 0) return false;
        break;
    }
    case 36:
        if (!ValidateLegacyDimensionAck(body)) return false;
        cursor.var64();
        cursor.signed32();
        position();
        position();
        cursor.signed32();
        break;
    case 43: {
        const auto type = cursor.signed32();
        if (type < 0 || type > 1) return false;
        const auto playerPosition = position();
        const auto dimension = cursor.signed32();
        const auto spawnPosition = position();
        // BDS announces an unset player spawn with Undefined dimension and both invalid positions.
        constexpr auto minimum = std::numeric_limits<std::int32_t>::min();
        constexpr std::array unset{minimum, minimum, minimum};
        if ((dimension < 0 || dimension > 2) &&
            !(dimension == 3 && type == 0 && playerPosition == unset && spawnPosition == unset)) return false;
        break;
    }
    case 46:
        cursor.byte();
        if (!IsP975ContainerType(std::bit_cast<std::int8_t>(cursor.byte()))) return false;
        position();
        cursor.signed64();
        break;
    case 56:
        position();
        cursor.skip(body.size() - cursor.offset()); // The BlockActor projection already validated the NBT.
        break;
    case 86:
        cursor.string();
        position();
        cursor.finiteFloat();
        cursor.finiteFloat();
        break;
    case 303:
        position();
        cursor.boolean();
        break;
    default:
        return false;
    }
    if (!cursor.finished() || body.size() - copied > 8U * 1024U * 1024U - converted.size()) return false;
    converted.append(body.substr(copied));
    output.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
