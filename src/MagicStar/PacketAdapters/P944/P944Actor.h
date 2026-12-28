#pragma once

#include "MagicStar/PacketAdapters/P121/P121Actor.h"
#include "MagicStar/PacketAdapters/P121/P121ActorDirectory.h"
#include "MagicStar/PacketAdapters/P944/Data/P944ActorDirectory.h"
#include "MagicStar/PacketAdapters/P944/P944Item.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool IsP944VanillaActor(std::string_view name) {
    return std::ranges::binary_search(detail::kP944ActorNames, name);
}

namespace detail {
inline P2225ActorDataConversionStatus WriteLegacyClientActor(
    std::uint32_t id, std::string_view body, std::string& output, P2225ActorEnvelope& view,
    int protocol, auto writeItem, auto project) {
    using Status = P2225ActorDataConversionStatus;
    if (id == 13 && !(detail::FindP121RegistryDelta(protocol) ? IsP121VanillaActor(protocol, view.actor_type) :
                                                              IsP944VanillaActor(view.actor_type)))
        return Status::Unsupported;
    std::string projected;
    if ((id == 12 && protocol < 776) || (id == 13 && protocol <= 686)) {
        detail::StartGameCursor cursor(body);
        cursor.skip(view.metadata_end);
        detail::ReadP2225ActorProperties(cursor);
        // This rewrite begins after metadata, so only passenger offsets move.
        projected.reserve(body.size());
        projected.append(body.substr(0, cursor.offset()));
        if (id == 12 && !detail::AppendP121AbilityData(protocol, cursor, projected))
            return Status::Unsupported;
        if (protocol <= 686) {
            const auto links = cursor.count(cursor.var32(), 9);
            wire::appendVarUInt32(projected, links);
            for (std::uint32_t i = 0; i < links && cursor.valid(); ++i)
                projected.append(detail::ReadActorLinkWithoutAngularVelocity(body, cursor));
        }
        if (!cursor.valid()) return Status::Malformed;
        const auto removed = cursor.offset() - projected.size();
        projected.append(body.substr(cursor.offset()));
        view.passenger_offset -= removed;
        view.passenger_end -= removed;
        body = projected;
    } else if (id == 12) {
        detail::StartGameCursor cursor(body);
        cursor.skip(view.metadata_end);
        detail::ReadP2225ActorProperties(cursor);
        if (!detail::P975AbilityDataRepresentable(cursor)) return Status::Unsupported;
    }
    detail::LegacyActorMetadata layout;
    if (id == 13 && protocol <= 860)
        layout.spawnAttributes = detail::LegacyActorMetadata::SpawnAttributes::EarlyP121;
    if (protocol <= 819) {
        // 776 introduced RenderWhenInvisible, FilteredName and BedEnterPosition.
        const unsigned flagCount = protocol < 776 ? 119 : protocol < 786 ? 120 :
                                   protocol < 800 ? 123 : protocol < 818 ? 124 : 125;
        layout.secondFlagsMask = (std::uint64_t{1} << (flagCount - 64)) - 1;
        layout.maximumKey = protocol < 776 ? 131 : protocol < 800 ? 133 : 135;
        layout.shulker = detail::LegacyActorMetadata::ShulkerFields::Legacy;
    }
    return detail::WriteLegacyActorEnvelope(body, view, output, writeItem,
        project, layout);
}
} // namespace detail

template <Legacy924Or944 Target = Legacy924Or944::P944>
[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225ActorToP944(
    std::uint32_t id, std::string_view body, std::string& output, const P944ItemBinding* binding,
    int protocol = 944) {
    using Status = P2225ActorDataConversionStatus;
    if (body.size() > kP2225ActorDataBodyBudget) return Status::TooLarge;
    detail::P2225ActorEnvelope view;
    Status status;
    switch (id) {
    case 12: status = detail::ReadP2225AddPlayer(body, view); break;
    case 13: status = detail::ReadP2225AddActor(body, view); break;
    case 15: status = detail::ReadP2225AddItemActor(body, view); break;
    case 39: status = detail::ReadP2225ActorData(body, view); break;
    default: return Status::Unsupported;
    }
    if (status != Status::Converted) return status;
    const auto writeItem = [&](const auto& item, auto& writer) {
        auto bytes = detail::WriteP944ItemInstance(item, binding);
        if (bytes) writer.append(*bytes);
        else if (id == 12) writer.zero(); // The held item is visual here; inventory stays authoritative.
        else writer.unsupported();
    };
    return detail::WriteLegacyClientActor(id, body, output, view, protocol, writeItem,
        SelectLegacyBlockProjector(protocol == 944 && Target == Legacy924Or944::P924 ? 924 : protocol));
}

} // namespace magicstar::packet_adapters
