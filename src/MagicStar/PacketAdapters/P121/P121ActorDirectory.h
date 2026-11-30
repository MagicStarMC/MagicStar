#pragma once

#include <algorithm>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/NetworkNbtReader.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P121/Data/P121RegistryDelta.h"
#include "MagicStar/PacketAdapters/P944/Data/P944ActorDirectory.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool IsP121VanillaActor(int protocol, std::string_view name) {
    const auto* delta = detail::FindP121RegistryDelta(protocol);
    return delta && (std::ranges::binary_search(delta->addedActors, name) ||
        (std::ranges::binary_search(detail::kP944ActorNames, name) &&
         !std::ranges::binary_search(delta->removedActors, name)));
}

[[nodiscard]] inline bool BuildP121ActorDirectory(int protocol, std::string& output) {
    const auto* delta = detail::FindP121RegistryDelta(protocol);
    if (!delta || !delta->addedActors.empty()) return false;
    constexpr std::string_view base(detail::kP944ActorDirectory, sizeof(detail::kP944ActorDirectory) - 1);
    if (delta->removedActors.empty()) {
        output.assign(base);
        return true;
    }
    detail::PacketCursor cursor(base);
    detail::NetworkNbtValueView root, idList;
    if (!detail::ReadNetworkNbtCompoundView(cursor, base, root) || !cursor.finished() ||
        !detail::VisitNetworkNbtFields(root, [&](auto name, auto value) {
            if (name != "idlist" || value.type != 9 || idList.type != 0) return false;
            idList = value;
            return true;
        })) return false;
    std::string entities;
    std::uint32_t retained = 0;
    if (!detail::VisitNetworkNbtList(idList, [&](auto entry) {
        std::string_view identifier;
        if (!detail::VisitNetworkNbtFields(entry, [&](auto name, auto field) {
            if (name != "id") return true;
            if (field.type != 8 || !identifier.empty()) return false;
            detail::PacketCursor value(field.payload);
            identifier = value.readString();
            return value.finished();
        }) || identifier.empty()) return false;
        if (!std::ranges::binary_search(delta->removedActors, identifier)) {
            entities.append(entry.payload);
            ++retained;
        }
        return true;
    }) || retained != detail::kP944ActorNames.size() - delta->removedActors.size()) return false;

    // Preserve the root and idlist header, then replace the list length and rows.
    const auto lengthOffset = static_cast<std::size_t>(idList.payload.data() - base.data()) + 1;
    std::string converted(base.substr(0, lengthOffset));
    wire::appendVarUInt32(converted, 2 * retained);
    converted.append(entities);
    converted.push_back('\0');
    output.swap(converted);
    return true;
}

} // namespace magicstar::packet_adapters
