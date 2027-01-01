#include "MagicStar/Translation/StackRequest.h"
#include "MagicStar/Registries/Items120.h"

#include <algorithm>

namespace magicstar::translation {

bool StackRequest::ingredient() {
    const auto variant = route.client >= 2168 ? cursor.var32() : 0;
    auto type = cursor.byte();
    if ((route.client >= 2168 && (type != variant || type > 3)) || type > 4) return false;
    const auto& items = scope.exchange.items;
    std::string_view value;
    std::int32_t metadata{};
    std::int16_t hostId{};
    if (type == 1 && route.client <= 1001) {
        const auto clientId = std::bit_cast<std::int16_t>(cursor.little16());
        if (!clientId) type = 0;
        else {
            metadata = std::bit_cast<std::int16_t>(cursor.little16());
            const auto variants = BlockItem120::fromClient(route.client, clientId);
            if (route.client <= 671 && clientId == items.announcedId("minecraft:skull")) {
                if (metadata < 0 || static_cast<size_t>(metadata) >= std::size(skulls120)) return false;
                const auto& skull = skulls120[metadata];
                if (!items.KnowsHostId(skull.id)) return false;
                value = skull.name;
                hostId = skull.id;
                metadata = 0;
            } else if (variants.size() > 1) {
                auto selected = std::ranges::find(variants, metadata, &BlockItem120::ingredient);
                if (metadata < 0 || selected == variants.end() || !items.KnowsHostId(selected->hostId))
                    return false;
                value = selected->name;
                hostId = selected->hostId;
                metadata = 0;
            } else {
                value = items.FindTargetName(clientId).value_or(std::string_view{});
                hostId = items.SourceId(clientId).value_or(0);
            }
        }
    } else if (type) {
        value = cursor.readString();
        if (type == 1 || type == 4) {
            metadata = type == 1 ? cursor.signed32() : std::bit_cast<std::int16_t>(cursor.little16());
            type = 1;
            const auto clientId = route.client <= 671 ? items.announcedId(value) : items.TargetIdForName(value);
            if (clientId) {
                hostId = items.SourceId(*clientId).value_or(0);
                value = items.FindTargetName(*clientId).value_or(std::string_view{});
            }
        } else if (type == 2) metadata = route.client <= 1001 ? cursor.byte() : cursor.little16();
    }
    const auto count = route.client <= 1001 ? cursor.signed32() : cursor.little16();
    if (!cursor.valid() || count < 0 || count > 65535 || value.size() > 4096 ||
        value.find('\0') != std::string_view::npos || (type && value.empty())) return false;
    if (type == 1 && (!hostId || value.size() > 256 || metadata < -32768 || metadata > 32767)) return false;
    if (route.host >= 2168) out.varUInt32(type);
    out.byte(type);
    if (type == 1) {
        if (route.host <= 1001) {
            out.little16(static_cast<std::uint16_t>(hostId));
            out.little16(static_cast<std::uint16_t>(metadata));
        } else {
            out.string(value);
            out.varSigned32(metadata);
        }
    } else if (type) {
        out.string(value);
        if (type == 2) {
            if (route.host >= 2168) out.little16(static_cast<std::uint16_t>(metadata));
            else if (metadata <= 255) out.byte(static_cast<std::uint8_t>(metadata));
            else return false;
        }
    }
    if (route.host >= 2168) out.little16(static_cast<std::uint16_t>(count));
    else out.varSigned32(count);
    return true;
}

bool StackRequest::resultItem() {
    const auto& items = scope.exchange.items;
    std::string_view name;
    std::int32_t metadata{};
    std::uint16_t count{};
    std::uint32_t block{};
    std::optional<std::int16_t> id;
    std::optional<std::uint32_t> projected;
    if (route.client >= 2168) {
        if (cursor.var32() != 1 || cursor.byte() != 1) return false;
        name = cursor.readString();
        metadata = cursor.signed32();
        count = cursor.little16();
        block = cursor.var32();
        if (const auto clientId = items.TargetIdForName(name)) id = items.SourceId(*clientId);
    } else {
        const auto clientId = cursor.signed32();
        count = cursor.little16();
        metadata = static_cast<std::int32_t>(cursor.var32());
        block = std::bit_cast<std::uint32_t>(cursor.signed32());
        if (route.client <= 671) {
            auto identity = scope.exchange.stack(clientId, metadata, block);
            if (!identity) return false;
            id = identity->item;
            projected = identity->block;
            if (identity->aux) metadata = static_cast<std::int32_t>(*identity->aux);
            name = items.FindName(*id).value_or(std::string_view{});
        } else {
            name = items.FindTargetName(clientId).value_or(std::string_view{});
            id = items.SourceId(clientId);
        }
    }
    const auto nbt = cursor.readString();
    if (!projected) projected = scope.exchange.block(block);
    if (!cursor.valid() || !id || !*id || !count || count > 32767 || name.empty() ||
        metadata < 0 || metadata > 32767 || !projected) return false;
    if (route.host >= 2168) {
        out.varUInt32(1);
        out.byte(1);
        out.string(name);
        out.varSigned32(metadata);
        out.little16(count);
        out.varUInt32(*projected);
    } else {
        out.varSigned32(*id);
        out.little16(count);
        out.varUInt32(static_cast<std::uint32_t>(metadata));
        out.varSigned32(std::bit_cast<std::int32_t>(*projected));
    }
    out.string(nbt);
    return true;
}
} // namespace magicstar::translation
