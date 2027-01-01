#include "MagicStar/Translation/Inventory.h"

#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/PacketAdapters/P975/P975Item.h"
#include "MagicStar/Registries/Items120.h"
#include "MagicStar/Translation/StackResponse.h"

#include <algorithm>

namespace magicstar::translation {
using namespace packet_adapters;

std::optional<std::int16_t> Exchange::id(std::int32_t value) const {
    return direction == PacketDirection::ServerToClient ? items.TargetId(value) : items.SourceId(value);
}
std::optional<std::uint32_t> Exchange::block(std::uint32_t value) const {
    if (!value) return 0;
    return direction == PacketDirection::ServerToClient ? blocks.toClient(value) : blocks.toHost(value);
}

std::optional<Exchange::StackIdentity> Exchange::stack(
    std::int32_t item, std::uint32_t metadata, std::uint32_t state) const {
    const auto client = items.protocol();
    if (client <= 671) {
        if (direction == PacketDirection::ServerToClient) {
            for (std::uint32_t aux = 0; aux < std::size(skulls120); ++aux) {
                const auto& skull = skulls120[aux];
                if (item != skull.id) continue;
                auto id = items.announcedId("minecraft:skull");
                if (!id || metadata || state != skull.state || !items.KnowsHostId(item)) return {};
                return StackIdentity{*id, 0, aux};
            }
        } else if (item == items.announcedId("minecraft:skull")) {
            if (state || metadata >= std::size(skulls120)) return {};
            const auto& skull = skulls120[metadata];
            if (!items.KnowsHostId(skull.id)) return {};
            return StackIdentity{skull.id, skull.state, 0};
        }
        // The 1.20 chain is a non-block item. Its lightning rod has no
        // powered_bit. Only the actual vanilla stack defaults are reversible.
        const auto host = direction == PacketDirection::ServerToClient ? item : items.SourceId(item).value_or(0);
        if (host == -286 || host == -312) {
            const auto mapped = id(item);
            const auto modern = host == -286 ? 3830269682U : 1504023697U;
            const auto legacy = host == -286 ? 0U : 2155657291U;
            const auto down = direction == PacketDirection::ServerToClient;
            if (!mapped || metadata || state != (down ? modern : legacy)) return {};
            return StackIdentity{*mapped, down ? legacy : modern};
        }
        // The state on a held item can differ from the placed block. Only
        // accept a complete, reversible pair from the two creative catalogs.
        if (direction == PacketDirection::ServerToClient) {
            if (const auto* row = BlockItem120::fromHost(client, item)) {
                if (metadata || row->hostBlock(items.hostProtocol()) != state || !items.KnowsHostId(item)) return {};
                return StackIdentity{row->clientId, row->clientBlock};
            }
        } else if (const auto rows = BlockItem120::fromClient(client, item); !rows.empty()) {
            auto row = std::ranges::find(rows, state, &BlockItem120::clientBlock);
            if (metadata || row == rows.end() || !items.KnowsHostId(row->hostId)) return {};
            return StackIdentity{row->hostId, row->hostBlock(items.hostProtocol())};
        }
    }
    const auto mapped = id(item);
    const auto projected = block(state);
    if (!mapped || !projected) return {};
    return StackIdentity{*mapped, *projected};
}

bool ItemCodec::read(Cursor& cursor, Item& item) const {
    switch (source) {
    case ItemLayout::ShortAir: return detail::ReadP975LegacyItem(cursor, item);
    case ItemLayout::TaggedStack: return detail::ReadP975NetworkItem(cursor, item);
    case ItemLayout::Fixed: return ReadP2225ItemInstanceNew(cursor, item);
    }
    return false;
}

void ItemCodec::air(Writer& out) const {
    if (target == ItemLayout::ShortAir) out.zero();
    else out.append(kEmptyNetworkItem);
}

bool ItemCodec::write(Writer& out, const Item& item) const {
    if (!item.item_id) {
        if (!detail::IsP944EmptyItem(item)) return false;
        air(out);
        return true;
    }
    auto identity = exchange.stack(item.item_id, item.metadata, item.block_network_id);
    const auto client = exchange.items.protocol();
    if (detail::P121UsesSharedBlockItemIds(client) && !item.metadata) {
        for (const auto& pair : detail::kP121SplitBlockItems) {
            if (exchange.direction == PacketDirection::ServerToClient &&
                item.item_id == pair.sourceId && exchange.block(item.block_network_id) == pair.targetBlock)
                identity = Exchange::StackIdentity{pair.targetId, pair.targetBlock};
            if (exchange.direction == PacketDirection::ClientToServer &&
                item.item_id == pair.targetId && item.block_network_id == pair.targetBlock) {
                if (const auto block = exchange.block(item.block_network_id))
                    identity = Exchange::StackIdentity{pair.sourceId, *block};
            }
        }
    }
    if (!identity && exchange.direction == PacketDirection::ServerToClient &&
        detail::NeedsP121LeafLitterDisplay(item, client)) {
        if (auto id = exchange.items.TargetId(-305)) identity = Exchange::StackIdentity{*id, 0xfffffffeU};
    }
    if (!identity || !identity->item || !item.count || identity->item == -158) return false;
    if (target == ItemLayout::ShortAir) detail::P975Signed32(out, identity->item);
    else detail::P975Fixed16(out, identity->item);
    out.append(item.count_bytes);
    if (identity->aux) out.var32(*identity->aux);
    else out.append(item.metadata_bytes);
    if (item.has_stack_network_id) {
        out.one();
        if (target == ItemLayout::TaggedStack) out.zero();
        out.append(item.stack_network_id_bytes);
    } else out.zero();
    if (target == ItemLayout::ShortAir) detail::P975Signed32(out, std::bit_cast<std::int32_t>(identity->block));
    else out.var32(identity->block);
    out.append(item.user_data_bytes);
    return true;
}

bool ItemCodec::transfer(Cursor& cursor, Writer& out) const {
    Item item;
    if (!read(cursor, item)) return false;
    if (!write(out, item)) out.unsupported();
    return true;
}

namespace {
using Container = P2225FullContainerNameView;
using Cursor = ItemCodec::Cursor;
using Writer = ItemCodec::Writer;
using Item = ItemCodec::Item;

void container(Writer& out, Container name, int target, std::optional<std::uint32_t> capacity) {
    if (target <= 944) {
        detail::WriteP944InventoryContainer(out, name,
            target == 944 ? Legacy924Or944::P944 : Legacy924Or944::P924, target, capacity);
    } else {
        if (name.name > stack_response::containerLimit(target)) out.unsupported();
        out.append(name.raw_bytes);
    }
}

bool content(Cursor& in, Writer& out, const ItemCodec& codec, ProtocolPair protocols, Window& window) {
    const auto id = in.var32();
    const auto count = in.var32();
    if (!in.countFits(count, protocols.source <= 975 ? 1 : 8) || count > 65536) return false;
    out.append(in.since(0));
    for (std::uint32_t i = 0; i < count; ++i)
        if (!codec.transfer(in, out)) return false;
    const auto name = detail::ReadP2225FullContainerName(in);
    if (!name) return false;
    container(out, *name, protocols.target, count);
    Item storage;
    if (!codec.read(in, storage)) return false;
    if (protocols.target >= 748 && !codec.write(out, storage)) out.unsupported();
    if (id && id == window.id) {
        window.slots = count;
        window.container = name->name;
        window.dynamic = name->dynamic_id;
    }
    return true;
}

bool slot(Cursor& in, Writer& out, const ItemCodec& codec, ProtocolPair protocols, const Window& window) {
    const auto id = protocols.source >= 2168 ? in.byte() : in.var32();
    const auto index = in.var32();
    if (id > 255 || !in.valid()) return false;
    if (protocols.target >= 2168) {
        const char value = static_cast<char>(id);
        out.append({&value, 1});
    } else out.var32(id);
    out.var32(index);
    const auto hasName = protocols.source < 975 || in.boolean();
    auto name = hasName ? detail::ReadP2225FullContainerName(in) : std::optional<Container>{};
    if (hasName && !name) return false;
    const auto hasStorage = protocols.source < 975 || in.boolean();
    Item storage;
    if (hasStorage && !codec.read(in, storage)) return false;
    if (protocols.target >= 975) {
        if (name) {
            out.one();
            container(out, *name, protocols.target, {});
        } else out.zero();
        if (hasStorage) out.one();
        else out.zero();
    } else if (name) {
        container(out, *name, protocols.target, {});
    } else {
        // Older slot deltas cannot omit the name. Recover it only from this
        // connection's current full snapshot or a reserved player window.
        std::uint8_t category = 0;
        if (id && id == window.id && index < window.slots && !window.dynamic)
            category = window.container;
        else if (protocols.target > 712 && id != 0 && id != 120 && !(id == 119 && !index))
            out.unsupported();
        const char raw[] = {static_cast<char>(category), 0};
        container(out, {category, {}, {raw, 2}}, protocols.target, {});
    }
    if (protocols.target >= 748 && (protocols.target < 975 || hasStorage) && !codec.write(out, storage))
        out.unsupported();
    return codec.transfer(in, out);
}

bool equipment(Frame frame, Cursor& in, Writer& out, const ItemCodec& codec, ProtocolPair protocols,
               Exchange exchange, std::uint64_t player) {
    std::size_t offset = 0;
    auto actor = wire::readVarUInt<std::uint64_t>(frame.body, offset);
    if (!actor || !*actor) return false;
    const auto remote = exchange.direction == PacketDirection::ServerToClient && player && *actor != player;
    if (exchange.direction == PacketDirection::ClientToServer && *actor != player) return false;
    out.append(in.take(offset));
    for (unsigned i = 0; i < (frame.id == 31 ? 1U : 5U); ++i) {
        Item item;
        if (!codec.read(in, item)) return false;
        if (i == 4 && protocols.target <= 686) continue;
        if (!codec.write(out, item)) {
            if (remote && item.item_id) codec.air(out);
            else out.unsupported();
        }
    }
    if (frame.id == 31) out.append(in.take(3));
    return true;
}
} // namespace

Delivery inventory(ProtocolPair protocols, Frame frame, Exchange exchange, std::uint64_t player, Window& window) {
    if (frame.body.size() > kP2225InventoryBodyBudget) return {Action::Malformed};
    Cursor in(frame.body);
    Writer out;
    const ItemCodec codec(protocols, frame.id, exchange);
    bool valid;
    switch (frame.id) {
    case 49: valid = content(in, out, codec, protocols, window); break;
    case 50: valid = slot(in, out, codec, protocols, window); break;
    case 31: case 32: valid = equipment(frame, in, out, codec, protocols, exchange, player); break;
    default: return {Action::Unsupported};
    }
    if (!valid || !in.finished()) return {Action::Malformed};
    std::string body;
    if (out.finish(body) != P2225InventoryConversionStatus::Converted) return {Action::Unsupported};
    if (body == frame.body) return {Action::Pass};
    return Delivery::replace(frame.id, body);
}

} // namespace magicstar::translation
