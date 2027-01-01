#include "MagicStar/Translation/World.h"

#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P2259/P2259World.h"
#include "MagicStar/Registries/ItemTable.h"

#include <unordered_set>

namespace magicstar::translation {
using namespace packet_adapters;

namespace {
bool namedCompounds(detail::StartGameCursor& c, std::string_view encoded, auto& entries) {
    const auto count = c.count(c.var32(), 4);
    if (!count || count > 4096) return false;
    entries.reserve(count);
    std::unordered_set<std::string_view> names;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto name = c.readString();
        const auto start = c.offset();
        if (!c.valid() || name.empty() || !names.insert(name).second || !detail::ReadNetworkNbtCompound(c))
            return false;
        const auto compound = encoded.substr(start, c.offset() - start);
        if (!compound.starts_with(std::string_view{"\x0a\0", 2})) return false;
        entries.push_back({std::string(name), std::string(compound)});
    }
    return true;
}
} // namespace

std::shared_ptr<const Definitions> readDefinitions(std::string_view blocks, std::string_view components) {
    if (blocks.size() > kStartGameBodyBudget || components.size() > kItemRegistryBodyBudget) return {};
    auto result = std::make_shared<Definitions>();
    detail::StartGameCursor b(blocks);
    if (!namedCompounds(b, blocks, result->blocks) || !b.finished()) return {};
    if (!components.empty()) {
        detail::StartGameCursor c(components);
        for (const auto protocol : {685, 712, 729, 748, 766}) {
            if (c.var32() != static_cast<std::uint32_t>(protocol) ||
                !namedCompounds(c, components, result->items[protocol])) return {};
        }
        if (!c.finished()) return {};
    }
    return result;
}

std::string legacyComponents(const Definitions& definitions, const ItemTable& items) {
    const auto found = definitions.items.find(items.protocol() == 686 ? 685 : items.protocol());
    if (found == definitions.items.end()) return {};
    // Early #162 is a list of named compounds, separate from the ID table in #11.
    // Component IDs must be taken from that declaration, never from the host.
    detail::StartGameWriter writer;
    std::uint32_t count{};
    for (const auto& entry : found->second) {
        const auto id = items.announcedId(entry.name);
        if (!id) continue;
        ++count;
        writer.string(entry.name);
        writer.byte(10);
        writer.string({});
        writer.byte(10);
        writer.string("components");
        writer.bytes.append(entry.network_nbt, 2);
        writer.byte(3);
        writer.string("id");
        writer.varSigned32(*id);
        writer.byte(8);
        writer.string("name");
        writer.string(entry.name);
        writer.byte(0);
    }
    std::string body;
    wire::appendVarUInt32(body, count);
    body.append(writer.bytes);
    return body;
}

namespace {
constexpr std::uint64_t checksum(int protocol) {
    switch (protocol) {
    case 975: return 12362825084937591915ULL;
    case 1001: return 17428865979533043624ULL;
    case 2168: return 2895848103575852611ULL;
    case 2193: return 0xe21c8f23f7ac6cd2ULL;
    case 2225: return 0x449b4d8291a8c9a2ULL;
    case 2259: return p2259::kRegistryChecksum;
    default: return 0; // The older clients derive their vanilla palette locally.
    }
}

constexpr std::uint64_t hostChecksum(int host) {
    if (host == 819) return 0x785a70f4807d37acULL;
    if (host == 898) return 0x7685a5e8719968a1ULL;
    if (host == 944) return 0xab9193e9e7fe5c6bULL;
    return checksum(host);
}

bool vanilla(const detail::StartGameSnapshot& data, int host, const Definitions* expected) {
    if (!data.hashes || data.client_generation || data.base_game_version != "*" ||
        !data.entity_runtime_id || data.checksum != hostChecksum(host) || data.chat_restriction > 2 ||
        data.player_permissions > 3 || data.editor_migration || data.editor_world_type ||
        data.created_in_editor || data.exported_from_editor || data.education_offer ||
        data.education_features_enabled || data.server_editor_connection_policy ||
        data.allow_anonymous_block_drops_in_editor_worlds) return false;
    if (data.join && (data.join->gathering || data.join->store || data.join->presence)) return false;
    if (host < 2193) return data.block_properties.empty();
    // 2193 and 2225 enumerate the same vanilla definitions in different orders.
    if (!expected || data.block_properties.size() != expected->blocks.size()) return false;
    return std::is_permutation(data.block_properties.begin(), data.block_properties.end(), expected->blocks.begin(),
        [](auto const& left, auto const& right) {
            return left.name == right.name && left.network_nbt == right.network_nbt;
        });
}
} // namespace

Delivery startGame(Route route, std::string_view body, std::string_view embedded,
                   const std::shared_ptr<const Definitions>& definitions, AnnouncedPlayer& player) {
    if (!route.known() || body.size() > kStartGameBodyBudget) return {Action::Malformed};
    detail::StartGameCursor c(body);
    detail::StartGameSnapshot data;
    detail::P2225StartGameSnapshotReader reader{data, body};
    const auto status = detail::VisitHostStartGameThroughJoin(route.host, c, reader);
    if (status == StartGameConversionStatus::UnsupportedWorld) return {Action::Unsupported};
    if (status != StartGameConversionStatus::Converted ||
        !(route.host <= 898 ? c.finished() : detail::ReadCompleteStartGameTelemetry(c, data)))
        return {Action::Malformed};
    if (!vanilla(data, route.host, definitions.get())) return {Action::Unsupported};
    if (route.embeddedItems() && !detail::ValidateP121EmbeddedItemRegistry(embedded))
        return {Action::Malformed};
    if (route.client <= 1001 && std::ranges::any_of(data.game_rules, [](const auto& rule) {
            return rule.value.index() == 0;
        })) return {Action::Unsupported};
    std::span<const detail::StartGameBlockDefinition> properties;
    if (route.client == 2259) {
        static const auto copper = readDefinitions(p2259::BlockDefinitions());
        if (!copper) return {Action::Unsupported};
        properties = copper->blocks;
    } else if (route.client >= 2193) {
        if (!definitions) return {Action::Unsupported};
        properties = definitions->blocks;
    }
    detail::StartGameWriter writer;
    writer.bytes.reserve(body.size() + embedded.size());
    detail::WriteStartGameWorld(writer, data, {properties, checksum(route.client), false}, route.client, embedded);
    if (route.client >= 924) {
        writer.boolean(data.join.has_value());
        if (data.join) {
            // Absent child records. 924 has one child, 2259 also carries managed chat.
            writer.bytes.append(route.client == 924 ? 1 : route.client == 2259 ? 4 : 3, '\0');
        }
        detail::WriteStartGameIds(writer, data);
    }
    if (writer.bytes.size() > kStartGameBodyBudget) return {Action::Unsupported};
    player = {data.entity_runtime_id, data.entity_unique_id};
    return Delivery::replace(11, writer.bytes);
}
} // namespace magicstar::translation
