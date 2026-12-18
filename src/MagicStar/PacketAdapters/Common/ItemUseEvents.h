#pragma once

#include <bit>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001/P1001StartGameAdapter.h"

namespace magicstar::packet_adapters {

namespace detail {

inline constexpr std::uint8_t kHurtActorEvent = 2;
inline constexpr std::uint8_t kFeedActorEvent = 57;

struct ActorEventView {
    std::uint64_t runtime;
    std::uint8_t event;
    std::int32_t data;
    std::size_t dataOffset;
    std::size_t positionOffset;
    bool hasPosition;
};

[[nodiscard]] inline std::optional<ActorEventView> ReadActorEvent(std::string_view body) {
    StartGameCursor cursor(body);
    const auto runtime = cursor.var64();
    const auto event = cursor.byte();
    const auto dataOffset = cursor.offset();
    const auto data = cursor.signed32();
    const auto positionOffset = cursor.offset();
    const auto hasPosition = cursor.boolean();
    if (hasPosition) {
        for (unsigned axis = 0; axis < 3; ++axis) cursor.finiteFloat();
    }
    if (!runtime || !cursor.finished()) return std::nullopt;
    return ActorEventView{runtime, event, data, dataOffset, positionOffset, hasPosition};
}

template <typename ResolveItem>
[[nodiscard]] inline std::optional<std::int32_t> ProjectPackedItemData(
    std::int32_t data, const ResolveItem& resolveItem) {
    if (data == 0) return 0;
    const auto packed = std::bit_cast<std::uint32_t>(data);
    if ((packed & 0xffffU) != 0) return std::nullopt;
    const auto item = std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(packed >> 16));
    const auto mapped = resolveItem(item);
    if (!mapped || *mapped == 0) return std::nullopt;
    return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint16_t>(*mapped)) << 16);
}

} // namespace detail

enum class ActorEventPosition { Omitted, Optional };

template <typename ResolveItem, typename ValidateSharedEvent>
[[nodiscard]] inline bool ProjectActorEvent(
    std::string_view body, std::string& output, ActorEventPosition position,
    const ResolveItem& resolveItem, const ValidateSharedEvent& validateShared) {
    const auto view = detail::ReadActorEvent(body);
    if (!view) return false;
    // Older clients play Hurt at the actor. Its runtime and shared damage
    // cause remain meaningful without the server's explicit effect location.
    if (position == ActorEventPosition::Omitted && view->hasPosition && view->event != detail::kHurtActorEvent)
        return false;
    std::string converted;
    if (view->event == detail::kFeedActorEvent) {
        const auto data = detail::ProjectPackedItemData(view->data, resolveItem);
        if (!data) return false;
        const auto bits = std::bit_cast<std::uint32_t>(*data);
        converted.assign(body.substr(0, view->dataOffset));
        wire::appendVarUInt32(converted, (bits << 1) ^ (0U - (bits >> 31)));
    } else {
        if (!validateShared(view->event, view->data)) return false;
        converted.assign(body.substr(0, view->positionOffset));
    }
    if (position == ActorEventPosition::Optional) converted.append(body.substr(view->positionOffset));
    output.swap(converted);
    return true;
}

template <typename ResolveItem>
[[nodiscard]] inline bool ProjectCompletedItemUse(
    std::string_view body, std::string& output, const ResolveItem& resolveItem) {
    if (body.size() != 6) return false;
    const auto bits = static_cast<std::uint16_t>(static_cast<std::uint8_t>(body[0]) |
        (static_cast<std::uint16_t>(static_cast<std::uint8_t>(body[1])) << 8));
    const auto item = std::bit_cast<std::int16_t>(bits);
    const auto method = std::bit_cast<std::int32_t>(wire::little32(body.substr(2)));
    if (method < -1 || method > 16) return false;
    const auto mapped = item == 0 ? std::optional<std::int16_t>{0} : resolveItem(item);
    if (!mapped || (item != 0 && *mapped == 0)) return false;
    const auto target = static_cast<std::uint16_t>(*mapped);
    std::string converted(body);
    converted[0] = static_cast<char>(target & 0xffU);
    converted[1] = static_cast<char>(target >> 8);
    output.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
