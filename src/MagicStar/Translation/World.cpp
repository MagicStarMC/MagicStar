#include "MagicStar/Translation/World.h"

#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P2259/P2259World.h"

namespace magicstar::translation {
using namespace packet_adapters;

std::shared_ptr<const Definitions> readDefinitions(std::string_view encoded) {
    if (encoded.size() > kStartGameBodyBudget) return {};
    detail::StartGameCursor c(encoded);
    const auto count = c.count(c.var32(), 4);
    if (!count || count > 4096) return {};
    auto result = std::make_shared<Definitions>();
    result->reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto name = c.readString();
        const auto start = c.offset();
        if (!c.valid() || name.empty() || !detail::ReadNetworkNbtCompound(c)) return {};
        result->push_back({std::string(name), std::string(encoded.substr(start, c.offset() - start))});
    }
    if (!c.finished()) return {};
    return result;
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

bool vanilla(const detail::StartGameSnapshot& data, int host, const Definitions* expected) {
    if (!data.hashes || data.client_generation || data.base_game_version != "*" ||
        !data.entity_runtime_id || data.checksum != checksum(host) || data.chat_restriction > 2 ||
        data.player_permissions > 3 || data.editor_migration || data.editor_world_type ||
        data.created_in_editor || data.exported_from_editor || data.education_offer ||
        data.education_features_enabled || data.server_editor_connection_policy ||
        data.allow_anonymous_block_drops_in_editor_worlds) return false;
    if (data.join && (data.join->gathering || data.join->store || data.join->presence)) return false;
    if (host < 2193) return data.block_properties.empty();
    // 2193 and 2225 enumerate the same vanilla definitions in different orders.
    if (!expected || data.block_properties.size() != expected->size()) return false;
    return std::is_permutation(data.block_properties.begin(), data.block_properties.end(), expected->begin(),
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
    if (status != StartGameConversionStatus::Converted || !detail::ReadCompleteStartGameTelemetry(c, data))
        return {Action::Malformed};
    if (!vanilla(data, route.host, definitions.get())) return {Action::Unsupported};
    if (P121EmbedsItemRegistry(route.client) && !detail::ValidateP121EmbeddedItemRegistry(embedded))
        return {Action::Malformed};
    if (route.client <= 1001 && std::ranges::any_of(data.game_rules, [](const auto& rule) {
            return rule.value.index() == 0;
        })) return {Action::Unsupported};
    std::span<const detail::StartGameBlockDefinition> properties;
    if (route.client == 2259) {
        static const auto copper = readDefinitions(p2259::BlockDefinitions());
        if (!copper) return {Action::Unsupported};
        properties = *copper;
    } else if (route.client >= 2193) {
        if (!definitions) return {Action::Unsupported};
        properties = *definitions;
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
