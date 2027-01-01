#pragma once

#include <array>
#include <bit>
#include <span>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/Runtime/P120Protocol.h"
#include "MagicStar/PacketAdapters/Common/LegacyMobEffect.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P121/P685Requests.h"
#include "MagicStar/PacketAdapters/P924/P924Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975Gameplay.h"
#include "MagicStar/PacketAdapters/P975/P975NativeBootstrap.h"
#include "MagicStar/PacketAdapters/P975/P975PacketRoutes.h"
#include "MagicStar/PacketAdapters/P2225/P2225Animate.h"
#include "MagicStar/PacketAdapters/P2225/P2225CommandEditors.h"
#include "MagicStar/PacketAdapters/P2225/P2225TextReader.h"

namespace magicstar::packet_adapters {
namespace detail {

inline void AppendP121String(std::string& body, std::string_view value) {
    wire::appendVarUInt32(body, static_cast<std::uint32_t>(value.size()));
    body.append(value);
}

inline auto P121TextNames(unsigned category) -> std::span<const std::string_view> {
    // BDS 1.21.132.3 serializes the enum names in lowercase on the wire.
    static constexpr std::array<std::string_view, 6> plain{
        "raw", "tip", "systemmessage", "textobjectwhisper", "textobjectannouncement", "textobject"};
    static constexpr std::array<std::string_view, 3> authored{"chat", "whisper", "announcement"};
    static constexpr std::array<std::string_view, 3> translated{"translate", "popup", "jukeboxpopup"};
    switch (category) {
        case 0: return plain;
        case 1: return authored;
        case 2: return translated;
        default: return {};
    }
}

// Protocol 898 places the category's table of names before the type.
// Callers validate the stripped frame according to its direction.
inline bool StripP898TextNames(std::string_view body, std::string& fixed) {
    if (body.size() > 512U * 1024U) return false;
    PacketCursor cursor(body);
    cursor.boolean();
    const auto names = P121TextNames(cursor.byte());
    if (names.empty()) return false;
    for (const auto name : names)
        if (cursor.readString() != name) return false;
    if (!cursor.valid()) return false;
    fixed.assign(body.substr(0, 2));
    fixed.append(body.substr(cursor.offset()));
    return true;
}

} // namespace detail

[[nodiscard]] inline bool ConvertP2225TextToP121(int protocol, std::string_view body, std::string& output) {
    if ((!P121ReadinessBit(protocol) && !P120ReadinessBit(protocol)) || body.size() > 512U * 1024U ||
        !detail::ReadText(body, detail::TextLayout::Fixed2225)) return false;
    detail::PacketCursor cursor(body);
    const auto translated = cursor.boolean();
    const auto category = cursor.byte();
    const auto type = cursor.byte();
    std::string converted;
    if (protocol == 898) {
        converted.append(body.substr(0, 2));
        for (const auto name : detail::P121TextNames(category)) detail::AppendP121String(converted, name);
        converted.append(body.substr(2));
    } else {
        converted.push_back(static_cast<char>(type));
        converted.push_back(static_cast<char>(translated));
        const auto fields = cursor.offset();
        if (category == 1) cursor.string();
        const auto message = cursor.offset();
        cursor.string();
        const auto afterMessage = cursor.offset();
        if (category == 2) {
            const auto count = cursor.var32();
            for (std::uint32_t i = 0; i < count; ++i) cursor.string();
        }
        cursor.string(); cursor.string();
        const auto end = cursor.offset();
        const auto filtered = cursor.boolean() ? cursor.readString() : std::string_view{};
        if (protocol <= 671 && !filtered.empty()) {
            converted.append(body.substr(fields, message - fields));
            detail::AppendP121String(converted, filtered);
            converted.append(body.substr(afterMessage, end - afterMessage));
        } else {
            converted.append(body.substr(fields, end - fields));
            if (protocol > 671) detail::AppendP121String(converted, filtered);
        }
    }
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP121TextToP2225(int protocol, std::string_view body, std::string& output) {
    if ((!P121ReadinessBit(protocol) && !P120ReadinessBit(protocol)) || body.size() > 512U * 1024U) return false;
    detail::PacketCursor cursor(body);
    std::string converted;
    if (protocol == 898) {
        if (!detail::StripP898TextNames(body, converted)) return false;
    } else {
        if (cursor.byte() != 1) return false;
        converted.push_back(static_cast<char>(cursor.boolean()));
        if (!cursor.valid()) return false;
        converted.append("\1\1", 2);
        const auto fields = cursor.offset();
        cursor.string(); cursor.string(); cursor.string(); cursor.string();
        const auto filter = cursor.offset();
        const auto filtered = protocol <= 671 ? std::string_view{} : cursor.readString();
        if (!cursor.finished()) return false;
        converted.append(body.substr(fields, filter - fields));
        converted.push_back(static_cast<char>(!filtered.empty()));
        if (!filtered.empty()) detail::AppendP121String(converted, filtered);
    }
    const auto parsed = detail::ReadText(converted, detail::TextLayout::Fixed2225);
    if (!parsed || parsed->type != 1) return false;
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP121InteractToP2225(
    std::string_view body, std::string& output, std::uint64_t playerRuntime) {
    detail::PacketCursor cursor(body);
    const auto action = cursor.byte();
    const auto actor = cursor.var64();
    const auto position = cursor.offset();
    const bool hasPosition = action == 3 || action == 4;
    if (hasPosition) for (unsigned i = 0; i < 3; ++i) cursor.finiteFloat();
    if (!cursor.finished() || action < 3 || action > 6 ||
        (action == 6 && actor != 0 && actor != playerRuntime)) return false;
    std::string converted(body);
    converted.insert(position, 1, static_cast<char>(hasPosition));
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP121CommandRequestToP2225(std::string_view body, std::string& output) {
    if (body.size() > 1024U * 1024U) return false;
    detail::PacketCursor cursor(body);
    const auto command = cursor.readString();
    if (command.empty() || cursor.var32() != 0) return false;
    const auto origin = cursor.offset();
    cursor.skip(16);
    cursor.string();
    const auto endOrigin = cursor.offset();
    const auto internal = cursor.boolean();
    const auto version = cursor.signed32();
    if (!cursor.finished() || internal || version < 0) return false;
    std::string converted;
    detail::AppendP121String(converted, command);
    detail::AppendP121String(converted, "player");
    converted.append(body.substr(origin, endOrigin - origin));
    converted.append(9, '\0'); // No actor ID for the old player origin; the request is not internal.
    detail::AppendP121String(converted, "latest"); // The directory describes native command semantics.
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP2225CommandOutputToP121(std::string_view body, std::string& output) {
    if (body.size() > 1024U * 1024U || !detail::ValidatePlayerCommandOutput(body)) return false;
    detail::PacketCursor cursor(body);
    cursor.string();
    const auto origin = cursor.offset();
    cursor.skip(16);
    cursor.string();
    const auto endOrigin = cursor.offset();
    cursor.skip(8);
    const auto type = cursor.readString();
    constexpr std::array<std::string_view, 5> types{"none", "lastoutput", "silent", "alloutput", "dataset"};
    unsigned oldType = 0;
    while (oldType < types.size() && types[oldType] != type) ++oldType;
    if (oldType == types.size()) return false;
    const auto success = cursor.little32();
    const auto count = cursor.var32();
    std::string converted(1, '\0'); // Player origin.
    converted.append(body.substr(origin, endOrigin - origin));
    converted.push_back(static_cast<char>(oldType));
    wire::appendVarUInt32(converted, success);
    wire::appendVarUInt32(converted, count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto message = cursor.readString();
        converted.push_back(static_cast<char>(cursor.boolean()));
        detail::AppendP121String(converted, message);
        const auto start = cursor.offset();
        const auto parameters = cursor.var32();
        for (std::uint32_t j = 0; j < parameters; ++j) cursor.string();
        converted.append(body.substr(start, cursor.offset() - start));
    }
    const auto dataset = cursor.boolean() ? cursor.readString() : std::string_view{};
    if (oldType == 4) detail::AppendP121String(converted, dataset);
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP121AnimateToP2225(
    int protocol, std::string_view body, std::string& output, std::uint64_t playerRuntime) {
    detail::PacketCursor cursor(body);
    const auto action = cursor.signed32();
    const auto runtimeStart = cursor.offset();
    const auto runtime = cursor.var64();
    const auto data = cursor.offset();
    if (protocol >= 859) cursor.finiteFloat();
    if (!cursor.finished() || runtime != playerRuntime || runtime == 0 ||
        (action != 1 && action != 3)) return false;
    std::string converted(1, static_cast<char>(action));
    converted.append(body.substr(runtimeStart, data - runtimeStart));
    if (protocol >= 859) converted.append(body.substr(data, 4));
    else converted.append(4, '\0');
    converted.append(2, '\0');
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool IsP121SelfInteractionSwing(std::string_view body, std::uint64_t recipient) {
    if (!recipient || body.empty() || body.front() != 1) return false;
    detail::PacketCursor cursor(body.substr(1));
    if (cursor.var64() != recipient) return false;
    cursor.finiteFloat();
    if (!cursor.boolean() || cursor.readString() != "interact") return false;
    cursor.boolean();
    return cursor.finished();
}

[[nodiscard]] inline bool ConvertP2225AnimateToP121(int protocol, std::string_view body, std::string& output) {
    std::string envelope;
    if (ProjectP2225LegacyAnimate(body, envelope) != AnimateConversionStatus::Converted) return false;
    detail::PacketCursor cursor(envelope);
    const auto action = cursor.byte();
    cursor.var64();
    std::string converted;
    wire::appendVarUInt32(converted, 2U * action);
    converted.append(envelope, 1, cursor.offset() - 1 + (protocol >= 859 ? 4 : 0));
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP2225MobEffectToP121(int protocol, std::string_view body, std::string& output) {
    if (!P121ReadinessBit(protocol)) return false;
    detail::PacketCursor cursor(body);
    const auto effect = ReadLegacyMobEffect(cursor, protocol);
    if (!cursor.finished() || !effect.supported) return false;
    if (protocol >= 748) {
        std::string(body.substr(0, body.size() - (protocol < 898 ? 1 : 0))).swap(output);
        return true;
    }
    std::string projected(body.substr(0, effect.tickOffset));
    for (unsigned shift = 0; shift < 64; shift += 8)
        projected.push_back(static_cast<char>(effect.tick >> shift));
    output.swap(projected);
    return true;
}

[[nodiscard]] inline bool ConvertP2225ChangeDimensionToP686(std::string_view body, std::string& output) {
    if (!ValidateP975NativeGameplayBody(61, body)) return false;
    detail::PacketCursor cursor(body);
    cursor.var32(); cursor.skip(13); // Position and respawn precede the optional loading-screen ID.
    std::string(body.substr(0, cursor.offset())).swap(output);
    return true;
}

[[nodiscard]] inline bool ConvertP2225GameRulesToEarlyP121(std::string_view body, std::string& output) {
    if (!ValidateP975NativeBootstrapBody(72, body)) return false;
    detail::PacketCursor cursor(body);
    const auto count = cursor.var32();
    std::string converted;
    wire::appendVarUInt32(converted, count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto rule = cursor.offset();
        cursor.string(); cursor.boolean();
        const auto type = cursor.var32();
        if (type == 2) {
            converted.append(body.substr(rule, cursor.offset() - rule));
            wire::appendVarUInt32(converted, cursor.little32());
        } else {
            cursor.skip(type == 1 ? 1 : 4);
            converted.append(body.substr(rule, cursor.offset() - rule));
        }
    }
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP2225MoveCorrectionToEarlyP121(
    std::string_view body, std::string& output, int protocol = 776) {
    if (!ValidateP975NativeGameplayBody(161, body)) return false;
    detail::PacketCursor cursor(body);
    const bool vehicle = cursor.byte() == 1;
    if (vehicle && protocol >= 712) { std::string(body).swap(output); return true; }
    cursor.skip(8 * sizeof(float));
    const auto vectorsEnd = vehicle ? cursor.offset() : 1 + 6 * sizeof(float);
    if (cursor.boolean()) cursor.skip(sizeof(float));
    std::string converted(body.substr(0, vectorsEnd));
    converted.append(body.substr(cursor.offset()));
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP2225ArmorDamageToP121(
    int protocol, std::string_view body, std::string& output) {
    if (!P121ReadinessBit(protocol) || protocol > 844 || body.size() > kP975GameplayBodyBudget) return false;
    detail::PacketCursor cursor(body);
    const auto count = cursor.count(cursor.var32(), 3);
    std::string converted;
    // 844 uses an unsigned list length and byte slots. Earlier clients consume
    // damage values in mask order, regardless of the native list order.
    if (protocol == 844) wire::appendVarUInt32(converted, count);
    std::array<std::int16_t, 5> damage{};
    unsigned mask = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto slot = cursor.signed32();
        if (slot < 0 || slot > 4) return false;
        if (protocol == 844) {
            converted.push_back(static_cast<char>(slot));
            converted.append(cursor.readBytes(2));
        } else {
            if (mask & (1U << slot)) return false;
            mask |= 1U << slot;
            damage[slot] = std::bit_cast<std::int16_t>(cursor.little16());
        }
    }
    if (!cursor.finished()) return false;
    if (protocol < 844) {
        if (protocol <= 686) mask &= 0x0fU;
        converted.push_back(static_cast<char>(mask));
        for (unsigned slot = 0; slot < damage.size(); ++slot) {
            if (!(mask & (1U << slot))) continue;
            const auto bits = static_cast<std::uint32_t>(damage[slot]);
            wire::appendVarUInt32(converted, (bits << 1) ^ (0U - (bits >> 31)));
        }
    }
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertP2225SetHudToP776(std::string_view body, std::string& output) {
    detail::PacketCursor cursor(body);
    const auto count = cursor.count(cursor.var32(), 1);
    if (count > 64) return false;
    std::string elements;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto element = cursor.signed32();
        if (element < 0) return false;
        if (element <= 10) elements.push_back(static_cast<char>(element));
    }
    const auto visibility = cursor.signed32();
    if (!cursor.finished() || visibility < 0 || visibility > 1) return false;
    std::string converted;
    wire::appendVarUInt32(converted, static_cast<std::uint32_t>(elements.size()));
    converted.append(elements);
    converted.push_back(static_cast<char>(visibility));
    output.swap(converted);
    return true;
}

[[nodiscard]] constexpr bool IsUnavailableEarlyP121Packet(int protocol, std::uint32_t id) {
    if ((!P121ReadinessBit(protocol) && !P120ReadinessBit(protocol)) || protocol > 819) return false;
    if (protocol <= 671) {
        const auto last = protocol >= 649 ? 308U : protocol >= 630 ? 307U :
                          protocol >= 618 ? 305U : protocol >= 594 ? 304U : 303U;
        if (id > last) return true;
    }
    if (id >= 329) return true;
    if (id == 328) return protocol < 818;
    if (id == 326 || id == 327) return protocol < 800;
    if (id >= 323 && id <= 325) return protocol < 786;
    if (id == 321 || id == 322) return protocol < 776;
    if (id == 320) return protocol < 766;
    if (id == 318 || id == 319) return protocol < 748 || (id == 319 && protocol >= 818);
    if (id == 316 || id == 317) return protocol < 729;
    if (id >= 312 && id <= 315) return protocol < 712;
    if (id == 310) return protocol < 686;
    return (id == 20 || id == 57) ? protocol >= 800 : (id == 24 || id == 120) && protocol >= 786;
}

[[nodiscard]] inline bool ConvertP924AnvilDamageToP2225(std::string_view body, std::string& output) {
    // Through 924, UBlockPos follows an obsolete damage byte. BDS decides the damage.
    detail::PacketCursor cursor(body);
    cursor.skip(1);
    std::size_t copied = cursor.offset();
    std::string converted;
    if (!detail::RewriteP924BlockPosForNative(body, cursor, converted, copied) || !cursor.finished()) return false;
    converted.append(body.substr(copied));
    output.swap(converted);
    return true;
}

// The caller validates the projected body with the native request policy before dispatch.
[[nodiscard]] inline bool ConvertLegacyPlayerRequest(
    int protocol, std::uint32_t id, std::string_view body, std::string& output) {
    if (body.size() > 1024 * 1024) return false;
    detail::PacketCursor cursor(body);
    std::string converted;
    if (id == 97 && protocol < 924) {
        const auto action = cursor.byte();
        const auto slot = cursor.byte();
        if (action > 4 || slot > 8) return false;
        wire::appendVarUInt32(converted, slot * 2U);
        converted.push_back(static_cast<char>(action));
        if (action < 4) wire::appendVarUInt32(converted, cursor.byte() * 2U);
        if (action == 3) wire::appendVarUInt32(converted, cursor.byte() * 2U);
        if (!cursor.valid()) return false;
        converted.append(body.substr(cursor.offset()));
    } else if (id == 125 && protocol < 944) {
        cursor.skip(2);
        cursor.var32();
        const auto yOffset = cursor.offset();
        const auto y = cursor.var32();
        if (!cursor.valid()) return false;
        converted.append(body.substr(0, yOffset));
        wire::appendVarUInt32(converted, (y << 1) ^ (0U - (y >> 31)));
        converted.append(body.substr(cursor.offset()));
    } else {
        converted.assign(body);
        if (id == 185 && protocol < 859) {
            if (body.size() != 11 || static_cast<unsigned char>(body[8]) > 3) return false;
            converted[8] = static_cast<char>(body[8] * 2);
        }
    }
    output.swap(converted);
    return true;
}

[[nodiscard]] constexpr P975ClientRoute ClassifyP121ClientPacket(int protocol, std::uint32_t id) {
    if (IsUnavailableEarlyP121Packet(protocol, id)) return P975ClientRoute::Discard;
    if (protocol == 685 && IsP685AdditionalRequest(id)) return P975ClientRoute::SpawnedWorld;
    if (id == 156 && protocol <= 766 && P121ReadinessBit(protocol)) return P975ClientRoute::SpawnedWorld;
    if (id == 322 && P121ReadinessBit(protocol)) return P975ClientRoute::SpawnedWorld;
    return ClassifyP975ClientPacket(id);
}

} // namespace magicstar::packet_adapters
