#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225Actor.h"
#include "MagicStar/PacketAdapters/P2259/P2259BlockItems.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters::p2259 {

[[nodiscard]] constexpr bool HandlesActorBlocks(PacketId id) {
    return id == 12 || id == 13 || id == 15 || id == 39;
}

[[nodiscard]] inline bool ProjectActorBlocks(
    PacketId id, std::string_view body, std::string& output,
    const P2225MinecartDisplayActor* display = nullptr) {
    using Status = P2225ActorDataConversionStatus;
    static_assert(kP2225ActorDataBodyBudget == kP2225InventoryBodyBudget);
    if (body.size() > kP2225ActorDataBodyBudget) return false;

    detail::P2225ActorEnvelope actor;
    Status status;
    switch (id) {
    case 12: status = detail::ReadP2225AddPlayer(body, actor); break;
    case 13: status = detail::ReadP2225AddActor(body, actor); break;
    case 15: status = detail::ReadP2225AddItemActor(body, actor); break;
    case 39: status = detail::ReadP2225ActorData(body, actor, display); break;
    default: return false;
    }
    if (status != Status::Converted) return false;

    detail::P2225InventoryWriter writer;
    std::size_t copied = 0;
    if (const auto& item = actor.item; item.block_network_id) {
        writer.append(body.substr(0, actor.item_offset));
        if (const auto target = ProjectExactBlock(item.block_network_id)) {
            writer.append(item.prefix_bytes);
            writer.append(item.stack_network_id_bytes);
            writer.var32(*target);
            writer.append(item.user_data_bytes);
        } else {
            // An empty hand preserves a player spawn. A drop needs its actual item.
            if (!actor.hasPlayerEquipment() || !item.item_id) return false;
            writer.append(kEmptyNetworkItem);
        }
        copied = actor.item_end;
    }

    // Key 16 is overloaded. A SetActorData delta alone has no actor type.
    const bool minecart = !CanonicalP2225DisplayMinecartType(actor.actor_type).empty();
    detail::P2225InventoryWriter metadata;
    std::uint32_t retained = 0;
    for (const auto& field : actor.metadata) {
        const bool block = field.key == 23 || (minecart && field.key == 16);
        if (block && field.type == 2 && field.integer != 0) {
            const auto target = ProjectExactBlock(std::bit_cast<std::uint32_t>(field.integer));
            if (!target) continue; // Omit only the unsupported visual state.
            metadata.append(body.substr(field.begin, field.value_offset - field.begin));
            metadata.var32((*target << 1) ^ (0U - (*target >> 31)));
        } else {
            metadata.append(body.substr(field.begin, field.end - field.begin));
        }
        ++retained;
    }
    std::string entries;
    if (metadata.finish(entries) != P2225InventoryConversionStatus::Converted) return false;
    writer.append(body.substr(copied, actor.metadata_offset - copied));
    writer.var32(retained);
    writer.append(entries);
    copied = actor.metadata_end;
    if (actor.passenger_present) {
        // 2225 lacks the block identity and pack UUID required by a 2259 seat.
        writer.append(body.substr(copied, actor.passenger_offset - copied));
        writer.zero();
        copied = actor.passenger_end;
    }
    writer.append(body.substr(copied));
    return writer.finish(output) == P2225InventoryConversionStatus::Converted;
}

} // namespace magicstar::packet_adapters::p2259
