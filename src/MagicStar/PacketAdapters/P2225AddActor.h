#pragma once

#include "MagicStar/PacketAdapters/P2225ActorData.h"

namespace magicstar::packet_adapters {

// Bodies only; independently follows the pinned p1001/p2225 AddActor schemas.
[[nodiscard]] inline P2225ActorDataConversionStatus convertP2225AddActorToP1001(
    std::string_view body, std::string& output
) {
    using Status = P2225ActorDataConversionStatus;
    if (body.size() > kP2225ActorDataBodyBudget) { return Status::TooLarge; }
    detail::StartGameCursor cursor(body);
    cursor.var64(); // ActorUniqueID
    cursor.var64(); // ActorRuntimeID
    cursor.string(); // Actor type
    for (unsigned index = 0; index < 10; ++index) { cursor.finiteFloat(); }
    auto attributes = cursor.count(cursor.var32(), 13);
    for (std::uint32_t index = 0; index < attributes && cursor.valid(); ++index) {
        cursor.string();
        for (unsigned scalar = 0; scalar < 3; ++scalar) { cursor.finiteFloat(); }
    }
    auto propertiesOffset = cursor.offset();
    auto projection = detail::projectP2225ActorPropertiesToP1001(body, cursor);
    if (!projection.complete) { return projection.status; }
    auto linksOffset = cursor.offset();
    auto links = cursor.count(cursor.var32(), 9);
    for (std::uint32_t index = 0; index < links && cursor.valid(); ++index) {
        cursor.var64();
        cursor.var64();
        (void)cursor.byte();
        cursor.booleans(2);
        cursor.finiteFloat();
    }
    auto optionalOffset = cursor.offset();
    auto passengerOfBlock = cursor.boolean();
    if (passengerOfBlock) {
        cursor.vars(3);
        for (unsigned index = 0; index < 5; ++index) { cursor.finiteFloat(); }
        (void)cursor.byte();
    }
    if (!cursor.finished()) { return Status::Malformed; }
    // p1001 has no passenger-of-block representation; dropping it would change riding semantics.
    if (passengerOfBlock) { return Status::Unsupported; }
    if (projection.status != Status::Converted) { return projection.status; }
    auto envelopeSize = propertiesOffset + optionalOffset - linksOffset;
    if (projection.bytes.size() > kP2225ActorDataBodyBudget - envelopeSize) { return Status::TooLarge; }
    std::string converted(body.substr(0, propertiesOffset));
    converted.append(projection.bytes);
    converted.append(body.substr(linksOffset, optionalOffset - linksOffset));
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
