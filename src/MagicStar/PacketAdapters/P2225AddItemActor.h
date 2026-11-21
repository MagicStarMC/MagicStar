#pragma once

#include "MagicStar/PacketAdapters/P2225ActorData.h"
#include "MagicStar/PacketAdapters/P2225Inventory.h"

namespace magicstar::packet_adapters {

// AddItemActor carries metadata only, unlike AddActor's metadata + property lists.
[[nodiscard]] inline P2225ActorDataConversionStatus convertP2225AddItemActorToP1001(
    std::string_view body, std::string& output
) {
    using Status = P2225ActorDataConversionStatus;
    if (body.size() > kP2225ActorDataBodyBudget) { return Status::TooLarge; }
    detail::StartGameCursor cursor(body);
    cursor.var64();
    cursor.var64();
    if (!cursor.valid()) { return Status::Malformed; }
    auto itemOffset = cursor.offset();
    detail::P2225InventoryCursor itemCursor(body.substr(itemOffset));
    P2225ItemInstanceNewView source;
    if (!ReadP2225ItemInstanceNew(itemCursor, source)) { return Status::Malformed; }
    auto itemBytes = itemCursor.offset();
    auto itemId = static_cast<std::int32_t>(source.item_id);
    auto extra = source.user_data;
    auto mapped = source.block_network_id == 0 ? std::optional<std::uint32_t>{0}
        : projectP2225BlockNetworkIdToP1001(source.block_network_id);
    std::string item;
    auto signedVar = [&](std::uint32_t bits) {
        wire::appendVarUInt32(item, (bits << 1) ^ (0U - (bits >> 31)));
    };
    signedVar(std::bit_cast<std::uint32_t>(itemId));
    if (itemId != 0) {
        // The p1001 dropped-item target uses legacy ItemInstance with a varint ID.
        item.append(source.count_bytes);
        item.append(source.metadata_bytes);
        item.push_back(source.has_stack_network_id ? '\1' : '\0');
        item.append(source.stack_network_id_bytes);
        signedVar(mapped.value_or(0));
        wire::appendVarUInt32(item, static_cast<std::uint32_t>(extra.size()));
        item.append(extra);
    }
    cursor.skip(itemBytes);
    auto positionOffset = cursor.offset();
    for (unsigned scalar = 0; scalar < 6; ++scalar) { cursor.finiteFloat(); }
    auto metadataOffset = cursor.offset();
    if (!cursor.valid()) { return Status::Malformed; }
    auto metadata = detail::projectP2225ActorMetadataToP1001(body, cursor);
    if (!metadata.complete) { return metadata.status; }
    auto fishingOffset = cursor.offset();
    cursor.booleans(1);
    if (!cursor.finished()) { return Status::Malformed; }
    // The old non-air user-data reader requires an actual buffer, including its empty NBT/lists.
    if (!mapped || (itemId != 0 && extra.empty())) { return Status::Unsupported; }
    if (metadata.status != Status::Converted) { return metadata.status; }
    std::string converted;
    auto append = [&](std::string_view bytes) {
        if (bytes.size() > kP2225ActorDataBodyBudget - converted.size()) { return false; }
        converted.append(bytes);
        return true;
    };
    if (!append(body.substr(0, itemOffset)) || !append(item)
        || !append(body.substr(positionOffset, metadataOffset - positionOffset))
        || !append(metadata.bytes) || !append(body.substr(fishingOffset))) { return Status::TooLarge; }
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
