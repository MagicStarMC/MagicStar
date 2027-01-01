#pragma once

#include "MagicStar/Registries/BlockMap.h"
#include "MagicStar/Registries/ItemTable.h"
#include "MagicStar/Translation/InventoryOutput.h"

namespace magicstar::translation {

struct Window {
    std::uint8_t id{};
    std::uint8_t type{};
    std::uint8_t container{};
    std::uint32_t slots{};
    std::optional<std::uint32_t> dynamic{};
    std::shared_ptr<const std::vector<std::uint32_t>> offers{};
};

struct Exchange {
    struct StackIdentity {
        std::int16_t item;
        std::uint32_t block;
        std::optional<std::uint32_t> aux{};
    };

    const ItemTable& items;
    const BlockMap& blocks;
    PacketDirection direction;

    std::optional<std::int16_t> id(std::int32_t value) const;
    std::optional<std::uint32_t> block(std::uint32_t value) const;
    std::optional<StackIdentity> stack(std::int32_t item, std::uint32_t metadata, std::uint32_t state) const;
};

enum class ItemLayout { ShortAir, TaggedStack, Fixed };
constexpr ItemLayout itemLayout(int protocol, std::uint32_t packet) {
    if (protocol >= 2168) return ItemLayout::Fixed;
    if (packet == 12 || packet == 15) return ItemLayout::ShortAir;
    if (protocol == 1001 || (protocol == 975 && (packet == 31 || packet == 50))) return ItemLayout::TaggedStack;
    return ItemLayout::ShortAir;
}

class ItemCodec {
public:
    ItemCodec(packet_adapters::ProtocolPair protocols, std::uint32_t packet, Exchange mapping)
        : source(itemLayout(protocols.source, packet)), target(itemLayout(protocols.target, packet)),
          exchange(mapping) {}

    using Cursor = packet_adapters::detail::P2225InventoryCursor;
    using Writer = packet_adapters::detail::P2225InventoryWriter;
    using Item = packet_adapters::P2225ItemInstanceNewView;

    bool read(Cursor& cursor, Item& item) const;
    bool write(Writer& out, const Item& item) const;
    bool transfer(Cursor& cursor, Writer& out) const;
    void air(Writer& out) const;

private:
    ItemLayout source;
    ItemLayout target;
    Exchange exchange;
};

Delivery inventory(packet_adapters::ProtocolPair protocols, Frame frame, Exchange exchange,
                   std::uint64_t player, Window& window);

} // namespace magicstar::translation
