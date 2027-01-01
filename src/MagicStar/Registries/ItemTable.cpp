#include "MagicStar/Registries/ItemTable.h"
#include "MagicStar/Registries/Items120.h"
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

// Vanilla client registries through 975 declare these block aliases.
// No transaction may use them as substitutes for the actual door items.
constexpr std::array<detail::P121NamedItem, 10> doorAliases{{
    {"minecraft:item.acacia_door", 196}, {"minecraft:item.birch_door", 194},
    {"minecraft:item.crimson_door", -244}, {"minecraft:item.dark_oak_door", 197},
    {"minecraft:item.iron_door", 71}, {"minecraft:item.jungle_door", 195},
    {"minecraft:item.mangrove_door", -493}, {"minecraft:item.spruce_door", 193},
    {"minecraft:item.warped_door", -245}, {"minecraft:item.wooden_door", 64}
}};

// SHA-256 over varuint(count) and complete native records ordered by signed
// network ID. BDS enumeration order changes across boots, even on one image.
constexpr std::string_view registryDigest(int host) {
    switch (host) {
    case 819: return "a4b0385d2cbafcad04e1e8511c1e747c2477025167d057d85742f52b5fcabc17";
    case 898: return "709d5562eef3633abbe9ae7ca7f5b8c2ace00d57483deb3be6672c18798b1bea";
    case 944: return "705d5bf20ca081440ed5d7d39b0a8d1effc4d0eb924a92970997deee992ba659";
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
    // Offline registry projection is independent of network admission. The
    // 819 host has its own signed-ID ordering and a pair of legacy aliases.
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
    const auto* sourceDelta = detail::FindP121RegistryDelta(route.host);
    const auto* legacy = Items120::get(route.client);
    const auto embedded = route.embeddedItems();
    if (embedded && !delta && !legacy) return {};
    std::shared_ptr<ItemTable> table(new ItemTable(route));
    table->entries.reserve(records.size());
    table->hostIds.reserve(records.size());
    std::bitset<65536> seen;
    std::string components;
    for (const auto& record : records) {
        table->hostIds.push_back(record.item_id);
        if (route.host == 819 && (record.name == "minecraft:chain" || record.name == "minecraft:item.chain"))
            continue; // No bijection to the modern iron_chain item and its block.
        const auto* fact = byName(detail::kP975ItemRegistryFacts, record.name);
        // Through 26.20 BDS registers ten item.*_door block aliases. They have no
        // authenticated gameplay identity on the other hosts.
        if (!fact && route.host <= 975 && record.name.starts_with("minecraft:item.")) continue;
        if (!fact) return {};
        // The 944 projection preserves server-assigned IDs for clients, but
        // the native 944 and 898 servers use the old table's target column.
        if (route.host == 819) {
            if (!sourceDelta || identity(*fact, route.host, sourceDelta) != record.item_id) return {};
        } else if (route.host <= 944) {
            const auto* native = byName(detail::kP944Items, record.name);
            if (!native || native->target_id != record.item_id) return {};
        } else if (identity(*fact, route.host, nullptr) != record.item_id) return {};
        auto id = legacy ? legacy->find(Items120::clientName(route.client, record.name)) :
                  route.native() ? std::optional{record.item_id} : identity(*fact, route.client, delta);
        if (legacy) {
            if (record.name == "minecraft:skull") continue; // obsolete placeholder, not a species
            const auto* variant = BlockItem120::fromHost(route.client, record.item_id);
            if (variant && variant->name != record.name) return {};
            // Modern registries still declare old placeholders such as "planks".
            // Do not bind them to the playable stack shared by six real items.
            if (id && !variant && !BlockItem120::fromClient(route.client, *id).empty()) continue;
        }
        if (!id) continue;
        const auto bits = static_cast<std::uint16_t>(*id);
        if (!bits || seen.test(bits)) return {};
        seen.set(bits);
        table->entries.push_back({fact->name, record.item_id, *id});
        if (legacy) continue;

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
    std::size_t announced = table->size();
    if (!legacy && route.client <= 975) {
        // Publish the client's own definitions without adding reversible
        // entries. For example, legacy chain and modern iron_chain do not
        // have interchangeable item and block IDs.
        using Declarations = std::span<const detail::P121NamedItem>;
        for (const auto rows : {delta ? delta->addedItems : Declarations{}, Declarations{doorAliases}}) {
            for (const auto& [name, id] : rows) {
                const auto bits = static_cast<std::uint16_t>(id);
                if (!bits || seen.test(bits)) return {};
                seen.set(bits);
                wire::appendVarUInt32(converted, static_cast<std::uint32_t>(name.size()));
                converted.append(name);
                converted.push_back(static_cast<char>(bits));
                converted.push_back(static_cast<char>(bits >> 8));
                if (embedded) {
                    converted.push_back(static_cast<char>(std::ranges::binary_search(delta->componentBasedItems, id)));
                } else {
                    converted.push_back(static_cast<char>(name == "minecraft:chain"));
                    // Version 2, empty component compound, as on the native #162.
                    converted.append("\x04\x0a\0\0", 4);
                }
                ++announced;
            }
        }
    }
    if (!table->size() || converted.size() + 5 > kItemRegistryBodyBudget) return {};
    table->byClient.resize(table->size());
    std::iota(table->byClient.begin(), table->byClient.end(), 0);
    std::ranges::sort(table->byClient, {}, [&](auto i) { return table->entries[i].client; });
    table->nameOrder = table->byClient;
    std::ranges::sort(table->nameOrder, {}, [&](auto i) { return table->entries[i].name; });
    if (legacy) return {std::move(table), legacy->embedded};
    std::string registry;
    registry.reserve(converted.size() + 5);
    wire::appendVarUInt32(registry, static_cast<std::uint32_t>(announced));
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
    if (route.client <= 671 && KnowsHostId(id))
        for (const auto& skull : skulls120)
            if (skull.id == id) return skull.name;
    if (const auto* item = BlockItem120::fromHost(route.client, id); item && KnowsHostId(id))
        return item->name;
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
std::optional<std::int16_t> ItemTable::announcedId(std::string_view name) const {
    if (const auto* legacy = Items120::get(route.client)) return legacy->find(name);
    if (const auto id = TargetIdForName(name)) return id;
    if (route.client > 975) return {};
    if (const auto* delta = detail::FindP121RegistryDelta(route.client)) {
        if (auto item = byName(delta->addedItems, name)) return item->id;
    }
    if (auto alias = byName(doorAliases, name)) return alias->id;
    return {};
}
bool ItemTable::ContainsName(std::string_view name) const { return TargetIdForName(name).has_value(); }
bool ItemTable::KnowsHostId(std::int32_t id) const { return std::ranges::binary_search(hostIds, id); }

} // namespace magicstar::translation
