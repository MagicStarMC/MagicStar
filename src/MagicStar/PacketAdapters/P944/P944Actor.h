#pragma once

#include "MagicStar/PacketAdapters/P944/Data/P944ActorDirectory.h"
#include "MagicStar/PacketAdapters/P944/P944Item.h"
#include "MagicStar/PacketAdapters/P975/P975Actor.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool IsP944VanillaActor(std::string_view name) {
    return std::ranges::binary_search(detail::kP944ActorNames, name);
}

template <Legacy924Or944 Target = Legacy924Or944::P944>
[[nodiscard]] inline P2225ActorDataConversionStatus ConvertP2225ActorToP944(
    std::uint32_t id, std::string_view body, std::string& output, const P944ItemBinding* binding) {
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
    if (id == 13 && !IsP944VanillaActor(view.actor_type)) return Status::Unsupported;
    if (id == 12) {
        detail::StartGameCursor cursor(body);
        cursor.skip(view.metadata_end);
        detail::ReadP2225ActorProperties(cursor);
        if (!detail::P975AbilityDataRepresentable(cursor)) return Status::Unsupported;
    }
    return detail::WriteLegacyActorEnvelope<Target == Legacy924Or944::P924 ? ProjectP2225BlockToP924 : ProjectP2225BlockToP944>(body, view, output,
        [&](const auto& item, auto& writer) {
            auto bytes = detail::WriteP944ItemInstance(item, binding);
            if (bytes) writer.append(*bytes);
            else if (id == 12) writer.zero(); // The held item is visual here; inventory stays authoritative.
            else writer.unsupported();
        });
}

} // namespace magicstar::packet_adapters
