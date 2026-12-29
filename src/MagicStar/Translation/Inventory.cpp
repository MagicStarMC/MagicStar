#include "MagicStar/Translation/Inventory.h"

#include "MagicStar/PacketAdapters/P944/P944Inventory.h"
#include "MagicStar/PacketAdapters/P975/P975Item.h"
#include "MagicStar/Translation/StackResponse.h"

namespace magicstar::translation {
using namespace packet_adapters;

std::optional<std::int16_t> Exchange::id(std::int32_t value) const {
    return direction == PacketDirection::ServerToClient ? items.TargetId(value) : items.SourceId(value);
}
std::optional<std::uint32_t> Exchange::block(std::uint32_t value) const {
    if (!value) return 0;
    return direction == PacketDirection::ServerToClient ? blocks.toClient(value) : blocks.toHost(value);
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
    auto id = exchange.id(item.item_id);
    auto block = exchange.block(item.block_network_id);
    const auto client = exchange.items.protocol();
    if (detail::P121UsesSharedBlockItemIds(client) && !item.metadata) {
        for (const auto& pair : detail::kP121SplitBlockItems) {
            if (exchange.direction == PacketDirection::ServerToClient &&
                item.item_id == pair.sourceId && block == pair.targetBlock) id = pair.targetId;
            if (exchange.direction == PacketDirection::ClientToServer &&
                item.item_id == pair.targetId && item.block_network_id == pair.targetBlock) id = pair.sourceId;
        }
    }
    if (!id && exchange.direction == PacketDirection::ServerToClient &&
        detail::NeedsP121LeafLitterDisplay(item, client)) {
        id = exchange.items.TargetId(-305);
        block = 0xfffffffeU;
    }
    if (!id || !block || !*id || !item.count || *id == -158) return false;
    if (target == ItemLayout::ShortAir) detail::P975Signed32(out, *id);
    else detail::P975Fixed16(out, *id);
    out.append(item.count_bytes);
    out.append(item.metadata_bytes);
    if (item.has_stack_network_id) {
        out.one();
        if (target == ItemLayout::TaggedStack) out.zero();
        out.append(item.stack_network_id_bytes);
    } else out.zero();
    if (target == ItemLayout::ShortAir) detail::P975Signed32(out, std::bit_cast<std::int32_t>(*block));
    else out.var32(*block);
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
