#include "MagicStar/Registries/Items120.h"
#include "MagicStar/Registries/BlockItems120Data.h"
#include "MagicStar/Runtime/P120Protocol.h"

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P120/Data/P589ItemComponentsData.h"
#include "MagicStar/PacketAdapters/P120/Data/P589ItemIdentityData.h"
#include "MagicStar/PacketAdapters/P120/Data/P594ItemComponentsData.h"
#include "MagicStar/PacketAdapters/P120/Data/P594ItemIdentityData.h"
#include "MagicStar/PacketAdapters/P120/Data/P622ItemComponentsData.h"
#include "MagicStar/PacketAdapters/P120/Data/P622ItemIdentityData.h"
#include "MagicStar/PacketAdapters/P120/Data/P630ItemComponentsData.h"
#include "MagicStar/PacketAdapters/P120/Data/P630ItemIdentityData.h"
#include "MagicStar/PacketAdapters/P120/Data/P649ItemComponentsData.h"
#include "MagicStar/PacketAdapters/P120/Data/P649ItemIdentityData.h"
#include "MagicStar/PacketAdapters/P120/Data/P662ItemComponentsData.h"
#include "MagicStar/PacketAdapters/P120/Data/P662ItemIdentityData.h"
#include "MagicStar/PacketAdapters/P120/Data/P671ItemComponentsData.h"
#include "MagicStar/PacketAdapters/P120/Data/P671ItemIdentityData.h"

#include <algorithm>
#include <array>
#include <vector>

namespace magicstar::translation {
namespace {
using namespace packet_adapters;

template<const auto& Rows>
const Items120* catalog(std::string_view components, std::size_t size) {
    static constexpr auto entries = [] {
        std::array<Items120::Entry, Rows.size()> items{};
        for (std::size_t i = 0; i < Rows.size(); ++i) {
            const auto& row = Rows[i];
            if constexpr (requires { row.identity; })
                items[i] = {row.identity.name, row.identity.item_id, row.component_based};
            else items[i] = {row.name, row.item_id, row.component_based};
        }
        return items;
    }();
    static const Items120 value = [=] {
        std::string field;
        field.reserve(size);
        wire::appendVarUInt32(field, static_cast<std::uint32_t>(entries.size()));
        for (const auto& item : entries) {
            wire::appendVarUInt32(field, static_cast<std::uint32_t>(item.name.size()));
            field.append(item.name);
            const auto id = static_cast<std::uint16_t>(item.id);
            field.push_back(static_cast<char>(id));
            field.push_back(static_cast<char>(id >> 8));
            field.push_back(static_cast<char>(item.component));
        }
        return Items120{entries, std::move(field), components};
    }();
    return value.embedded.size() == size ? &value : nullptr;
}
} // namespace

const BlockItem120* BlockItem120::fromHost(int protocol, std::int32_t id) {
    if (!P120ReadinessBit(protocol)) return nullptr;
    auto row = std::ranges::lower_bound(blockItems120, id, {}, &BlockItem120::hostId);
    for (; row != std::end(blockItems120) && row->hostId == id; ++row)
        if (protocol >= row->first && protocol <= row->last) return row;
    return nullptr;
}

const BlockItem120* BlockItem120::fromHost(int protocol, std::string_view name) {
    if (!P120ReadinessBit(protocol)) return nullptr;
    for (const auto& row : blockItems120)
        if (protocol >= row.first && protocol <= row.last && row.name == name) return &row;
    return nullptr;
}

std::span<const BlockItem120> BlockItem120::fromClient(int protocol, std::int32_t id) {
    const auto found = std::ranges::find(kP120Protocols, protocol);
    if (found == kP120Protocols.end()) return {};
    static const auto index = [] {
        std::array<std::vector<BlockItem120>, kP120Protocols.size()> rows;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            for (const auto& row : blockItems120)
                if (row.first <= kP120Protocols[i] && kP120Protocols[i] <= row.last) rows[i].push_back(row);
            std::ranges::sort(rows[i], {}, &BlockItem120::clientId);
        }
        return rows;
    }();
    const auto& rows = index[found - kP120Protocols.begin()];
    return std::ranges::equal_range(rows, id, {}, &BlockItem120::clientId);
}

const Items120* Items120::get(int protocol) {
    using namespace packet_adapters::detail;
    switch (protocol) {
    case 589: return catalog<kP589BdsItemFacts>(kP589BdsItemComponentBody, kP589BdsReferenceBodySize);
    case 594: return catalog<kP594BdsItemFacts>(kP594BdsItemComponentBody, kP594BdsReferenceBodySize);
    case 618: // The two stock releases have identical item, flag and component tables.
    case 622: return catalog<kP622BdsItemFacts>(kP622BdsItemComponentBody, kP622BdsReferenceBodySize);
    case 630: return catalog<kP630BdsItemFacts>(kP630BdsItemComponentBody, kP630BdsReferenceBodySize);
    case 649: return catalog<kP649BdsItemFacts>(kP649BdsItemComponentBody, kP649BdsReferenceBodySize);
    case 662: return catalog<kP662BdsItemFacts>(kP662BdsItemComponentBody, kP662BdsReferenceBodySize);
    case 671: return catalog<kP671BdsItemFacts>(kP671BdsItemComponentBody, kP671BdsReferenceBodySize);
    default: return nullptr;
    }
}

std::optional<std::int16_t> Items120::find(std::string_view name) const {
    auto found = std::ranges::lower_bound(entries, name, {}, &Entry::name);
    if (found == entries.end() || found->name != name) return {};
    return found->id;
}
} // namespace magicstar::translation
