#include "MagicStar/Registries/ItemTable.h"
#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P2168/Data/P2168ItemRegistryData.h"
#include "MagicStar/PacketAdapters/P2193/P2193ItemRegistry.h"
#include "MagicStar/PacketAdapters/P944/P944Registry.h"
#include "MagicStar/PacketAdapters/P975/Data/P975ItemRegistryData.h"

#include <numeric>

namespace magicstar::translation {
using namespace packet_adapters;
namespace {
using Fact = detail::P975ItemRegistryFact;

// SHA-256 over varuint(count) and complete native records ordered by signed
// network ID. BDS enumeration order changes across boots, even on one image.
constexpr std::string_view registryDigest(int host) {
    switch (host) {
    case 975: return "1b1841567418cd87756fdd77a5a3dc558638263fa9902d1c51c137606d3a015a";
    case 1001: return "28785536721eeca3544cea4b4a138b33ad2e8d4eb97b3457513c68d14d7950d7";
    case 2168: return "f4c6640566d892f11933c8eecc64f0264031f2b000e3a2f6335a999b6a3a58be";
    case 2193: return "f45d5d174bcef4d986eac37038b6388e91af99a369135a7166603e452d331902";
    case 2225: return detail::kP2193CanonicalSourceItemsSha256;
    default: return {};
    }
}

template<class Rows>
const typename Rows::value_type* byName(const Rows& rows, std::string_view name) {
    auto found = std::lower_bound(rows.begin(), rows.end(), name,
        [](const auto& entry, auto key) { return entry.name < key; });
    return found != rows.end() && found->name == name ? &*found : nullptr;
}

std::optional<std::int16_t> identity(const Fact& item, int protocol, const detail::P121RegistryDelta* delta) {
    switch (protocol) {
    case 2259: case 2225: return item.source_id;
    case 2193: return P2193ItemBinding::ToTargetItemId(item.source_id);
    case 2168: {
        const auto row = byName(detail::kP2168ItemRegistryFacts, item.name);
        if (!row || !row->target_id) return {};
        return row->target_id;
    }
    case 1001:
        // Two added names and a single shifted run in the stock 26.32 registry.
        if (item.name == "minecraft:music_disc_bounce") return 833;
        if (item.name == "minecraft:sulfur_spike") return -1125;
        if (item.target_id >= 833 && item.target_id <= 844) return item.target_id + 1;
        [[fallthrough]];
    case 975:
        if (!item.target_id) return {};
        return item.target_id;
    default:
        if (auto row = byName(detail::kP944Items, item.name))
            return detail::ProjectLegacyItemId(*row, protocol, delta);
        return {};
    }
}
} // namespace

PreparedItems ItemTable::prepare(Route route, std::string_view body, Digest digest) {
    using Record = detail::P2225ItemRegistryEntryView;
    std::vector<Record> records;
    if (!route.known() || !digest || detail::ReadP2225ItemRegistry(body, records) != ItemRegistryStatus::Converted)
        return {};
    std::ranges::sort(records, {}, &Record::item_id);
    std::string converted;
    converted.reserve(body.size());
    wire::appendVarUInt32(converted, static_cast<std::uint32_t>(records.size()));
    for (auto& record : records) converted.append(record.raw_entry);
    if (digest(converted) != registryDigest(route.host)) return {};
    converted.clear();

    const auto* delta = detail::FindP121RegistryDelta(route.client);
    const auto embedded = P121EmbedsItemRegistry(route.client);
    if (embedded && !delta) return {};
    std::shared_ptr<ItemTable> table(new ItemTable(route));
    table->entries.reserve(records.size());
    table->hostIds.reserve(records.size());
    std::bitset<65536> seen;
    std::string components;
    for (const auto& record : records) {
        table->hostIds.push_back(record.item_id);
        const auto* fact = byName(detail::kP975ItemRegistryFacts, record.name);
        // 26.20 still registers ten item.*_door block aliases. They have no
        // authenticated gameplay identity on the other hosts.
        if (!fact && route.host == 975 && record.name.starts_with("minecraft:item.")) continue;
        if (!fact || identity(*fact, route.host, nullptr) != record.item_id) return {};
        auto id = identity(*fact, route.client, delta);
        if (!id) continue;
        const auto bits = static_cast<std::uint16_t>(*id);
        if (!bits || seen.test(bits)) return {};
        seen.set(bits);
        table->entries.push_back({fact->name, record.item_id, *id});

        const auto offset = record.name.data() + record.name.size() - record.raw_entry.data();
        converted.append(record.raw_entry.substr(0, offset));
        converted.push_back(static_cast<char>(bits));
        converted.push_back(static_cast<char>(bits >> 8));
        if (embedded) {
            converted.push_back(static_cast<char>(std::ranges::binary_search(delta->componentBasedItems, *id)));
        } else {
            const auto prefix = record.raw_entry.size() - record.raw_nbt.size();
            converted.append(record.raw_entry.substr(offset + 2, prefix - offset - 2));
            if (!detail::ConvertP944ItemComponents(record.name, record.raw_nbt, components, route.client, route.host))
                return {};
            converted.append(components);
        }
    }
    if (!table->size() || converted.size() + 5 > kItemRegistryBodyBudget) return {};
    table->byClient.resize(table->size());
    std::iota(table->byClient.begin(), table->byClient.end(), 0);
    std::ranges::sort(table->byClient, {}, [&](auto i) { return table->entries[i].client; });
    table->nameOrder = table->byClient;
    std::ranges::sort(table->nameOrder, {}, [&](auto i) { return table->entries[i].name; });
    std::string registry;
    registry.reserve(converted.size() + 5);
    wire::appendVarUInt32(registry, static_cast<std::uint32_t>(table->size()));
    registry.append(converted);
    return {std::move(table), std::move(registry)};
}

const ItemTable::Entry* ItemTable::fromHost(std::int32_t id) const {
    auto it = std::ranges::lower_bound(entries, id, {}, &Entry::host);
    return it != entries.end() && it->host == id ? &*it : nullptr;
}
const ItemTable::Entry* ItemTable::fromClient(std::int32_t id) const {
    auto it = std::ranges::lower_bound(byClient, id, {}, [&](auto i) { return entries[i].client; });
    return it != byClient.end() && entries[*it].client == id ? &entries[*it] : nullptr;
}
std::optional<std::int16_t> ItemTable::TargetId(std::int32_t id) const {
    if (auto entry = fromHost(id)) return entry->client;
    return {};
}
std::optional<std::int16_t> ItemTable::SourceId(std::int32_t id) const {
    if (auto entry = fromClient(id)) return entry->host;
    return {};
}
std::optional<std::string_view> ItemTable::FindName(std::int32_t id) const {
    if (auto entry = fromHost(id)) return entry->name;
    return {};
}
std::optional<std::string_view> ItemTable::FindTargetName(std::int32_t id) const {
    if (auto entry = fromClient(id)) return entry->name;
    return {};
}
std::optional<std::int16_t> ItemTable::TargetIdForName(std::string_view name) const {
    auto it = std::ranges::lower_bound(nameOrder, name, {}, [&](auto i) { return entries[i].name; });
    if (it != nameOrder.end() && entries[*it].name == name) return entries[*it].client;
    return {};
}
bool ItemTable::ContainsName(std::string_view name) const { return TargetIdForName(name).has_value(); }
bool ItemTable::KnowsHostId(std::int32_t id) const { return std::ranges::binary_search(hostIds, id); }

} // namespace magicstar::translation
