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
    auto fixedId = itemCursor.take(2);
    auto count = itemCursor.take(2);
    auto metadataStart = itemCursor.offset();
    (void)itemCursor.var32();
    auto metadataBytes = itemCursor.since(metadataStart);
    auto hasNetId = itemCursor.boolean();
    auto netIdStart = itemCursor.offset();
    if (hasNetId) { (void)itemCursor.signed32(); }
    auto netIdBytes = itemCursor.since(netIdStart);
    auto blockId = itemCursor.var32();
    auto extra = itemCursor.slice();
    if (!itemCursor.valid()) { return Status::Malformed; }
    auto itemBytes = itemCursor.offset();
    auto idBits = static_cast<std::uint16_t>(static_cast<unsigned char>(fixedId[0]))
        | (static_cast<std::uint16_t>(static_cast<unsigned char>(fixedId[1])) << 8);
    auto itemId = static_cast<std::int32_t>(std::bit_cast<std::int16_t>(static_cast<std::uint16_t>(idBits)));
    auto mapped = blockId == 0 ? std::optional<std::uint32_t>{0} : projectP2225BlockNetworkIdToP1001(blockId);
    std::string item;
    auto signedVar = [&](std::uint32_t bits) {
        wire::appendVarUInt32(item, (bits << 1) ^ (0U - (bits >> 31)));
    };
    signedVar(std::bit_cast<std::uint32_t>(itemId));
    if (itemId != 0) {
        // Dropped items use legacy ItemInstance, not inventory's fixed-ID ItemInstanceNew.
        item.append(count);
        item.append(metadataBytes);
        item.push_back(hasNetId ? '\1' : '\0');
        item.append(netIdBytes);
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
