#include "MagicStar/Registries/BlockMap.h"
#include "MagicStar/Registries/Blocks120.h"
#include "MagicStar/Registries/NeutralStates.h"
#include "MagicStar/PacketAdapters/P2168/P2168BlockProjection.h"
#include "MagicStar/PacketAdapters/P2193/P2193BlockProjection.h"
#include "MagicStar/PacketAdapters/P2259/P2259BlockItems.h"
#include "MagicStar/PacketAdapters/P944/P944Registry.h"
#include "MagicStar/PacketAdapters/P975/P975BlockProjection.h"

#include <mutex>

namespace magicstar::translation {
using namespace packet_adapters;
namespace {
using Id = std::uint32_t;
using State = std::optional<Id>;
using Projection = State (*)(Id);
State vanilla(Id id) { return detail::findP2225BlockProjectionRow(id) ? State(id) : std::nullopt; }
State copper(Id id) {
    if (auto row = FindBlockProjectionRow(detail::kP2259TerrainReplacements, id)) return row->target;
    return vanilla(id);
}

State olderState(int protocol, Id id) {
    auto row = std::ranges::lower_bound(blockChanges120, id, {}, &BlockChange120::from);
    for (; row != std::end(blockChanges120) && row->from == id; ++row) {
        if (protocol >= row->first && protocol <= row->last)
            return row->to ? State(row->to) : std::nullopt;
    }
    return id;
}
} // namespace

class Palette {
    struct Substitution { Id local; Id reference; };
    std::vector<Substitution> changes;
    Projection exact = nullptr;
    Projection terrain = nullptr;
    const detail::P121RegistryDelta* delta = nullptr;
    int older = 0;

    State project(Id id) const {
        auto value = exact(id);
        return older && value ? olderState(older, *value) : value;
    }

    void build(int protocol) {
        if (P120ReadinessBit(protocol)) {
            older = protocol;
            protocol = 685;
        }
        switch (protocol) {
        case 2259: exact = p2259::ProjectExactBlock; terrain = copper; break;
        case 2225: exact = terrain = vanilla; return;
        case 2193: exact = ProjectP2225BlockNetworkIdToP2193; terrain = ProjectP2225TerrainBlockToP2193; break;
        case 2168: exact = ProjectP2225BlockNetworkIdToP2168; terrain = ProjectP2225TerrainBlockToP2168; break;
        case 1001: exact = projectP2225BlockNetworkIdToP1001; terrain = projectP2225TerrainBlockToP1001; break;
        case 975: exact = ProjectP2225BlockNetworkIdToP975; terrain = ProjectP2225TerrainBlockToP975; break;
        case 944: exact = ProjectP2225BlockToP944; terrain = ProjectP2225TerrainToP944; break;
        default:
            exact = SelectLegacyBlockProjector(protocol);
            terrain = ProjectP2225TerrainToP924;
            if (protocol <= 827) delta = detail::FindP121RegistryDelta(protocol);
        }

        // The old palettes lack corner and neighbour properties. Collapse a
        // group of typed subsets only when it has a unique neutral expansion.
        // Ambiguous or missing identities never fall back to a display alias.
        std::vector<Substitution> candidates;
        for (const auto& row : detail::kP2225BlockProjectionRows) {
            auto value = project(row.source);
            if (value && *value != row.source) candidates.push_back({*value, row.source});
        }
        std::ranges::sort(candidates, {}, &Substitution::local);
        for (auto first = candidates.begin(); first != candidates.end();) {
            auto end = std::find_if(first, candidates.end(), [&](auto e) { return e.local != first->local; });
            auto selected = first;
            if (end - first > 1) {
                auto neutral = [](auto entry) { return std::ranges::binary_search(neutralStates, entry.reference); };
                selected = std::find_if(first, end, neutral);
                if (selected != end && std::any_of(selected + 1, end, neutral)) selected = end;
            }
            if (selected != end && project(selected->local) != selected->local) changes.push_back(*selected);
            first = end;
        }
    }

public:
    static const Palette& get(int protocol) {
        static constexpr auto legacy = std::size(kP121SupportedProtocols);
        static constexpr auto modern = legacy + std::size(clients26);
        static constexpr auto count = modern + kP120Protocols.size();
        static Palette cache[count];
        static std::once_flag initialized[count];
        const auto index = P120ReadinessBit(protocol)
            ? modern + (std::ranges::find(kP120Protocols, protocol) - kP120Protocols.begin())
            : protocol < 924 ? std::ranges::find(kP121SupportedProtocols, protocol) - kP121SupportedProtocols.begin()
                             : legacy + (std::ranges::find(clients26, protocol) - std::begin(clients26));
        if (index >= count || (protocol < 924 && index == legacy) || (protocol >= 924 && index == modern)) {
            static const Palette unknown;
            return unknown;
        }
        std::call_once(initialized[index], [=] { cache[index].build(protocol); });
        return cache[index];
    }
    State reference(Id id) const {
        if (!exact) return {};
        if (project(id) == id) return id;
        auto found = std::ranges::lower_bound(changes, id, {}, &Substitution::local);
        if (found != changes.end() && found->local == id) return found->reference;
        return {};
    }
    State draw(Id id) const {
        if (!terrain) return {};
        auto value = delta ? ProjectP2225TerrainToP121(id, *delta) : terrain(id);
        if (!older || !value) return value;
        if (auto projected = olderState(older, *value)) return projected;
        // Multiple tallgrass variants were flattened into each plant. Keep
        // these aliases out of the reversible item and transaction paths.
        if (*value == 0xa88e6325U) return 0xf2b5e94aU;
        if (*value == 0xbbab0b0aU) return 0x33dc77e8U;
        return olderState(older, 0x80310e21U);
    }
    State reciprocal(Id id, const Palette& destination) const {
        auto source = reference(id);
        if (!source || !destination.exact) return {};
        auto projected = destination.project(*source);
        if (!projected || destination.reference(*projected) != source) return {};
        return projected;
    }
};

BlockMap::BlockMap(Route route) : host(Palette::get(route.host)), client(Palette::get(route.client)) {}
State BlockMap::display(Id id) const {
    auto source = host.reference(id);
    return source ? client.draw(*source) : State{};
}
State BlockMap::toClient(Id id) const { return host.reciprocal(id, client); }
State BlockMap::toHost(Id id) const { return client.reciprocal(id, host); }
bool BlockMap::known(Id id) const { return host.reference(id).has_value(); }

} // namespace magicstar::translation
