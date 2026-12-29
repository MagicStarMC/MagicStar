#include "MagicStar/Translation/Bootstrap.h"

#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P2225/P2225CameraPresets.h"
#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P944/P944AvailableCommands.h"
#include "MagicStar/PacketAdapters/P975/P975Biome.h"

namespace magicstar::translation {
using namespace packet_adapters;
namespace {
Delivery publish(Frame input, std::string_view body) {
    return input.body == body ? Delivery{Action::Pass} : Delivery::replace(input.id, body);
}

enum class CommandTypes { Early, BeforePoi, Current };
template<CommandTypes Source, CommandTypes Target>
bool symbol(std::uint32_t input, std::uint32_t& output) {
    // 2193 inserted PoiTag and PoiType before Command. The low field is
    // only a hard nonterminal for this class of parameter, never for enums.
    if constexpr (Source == CommandTypes::Early) {
        if ((input >> 20) == 1 && (input & 0xfffffU) >= 86) {
            if ((input & 0xfffffU) > 91) return false;
            input += 3;
        }
    } else if constexpr (Source == CommandTypes::BeforePoi) {
        if ((input >> 20) == 1 && (input & 0xfffffU) >= 87) {
            if ((input & 0xfffffU) > 92) return false;
            input += 2;
        }
    }
    if constexpr (Target == CommandTypes::Early) return detail::ProjectP944CommandSymbol(input, output);
    if constexpr (Target == CommandTypes::BeforePoi) return detail::P975CommandSymbol(input, output);
    output = input;
    return true;
}

template<CommandTypes Source>
P975AvailableCommandsConversionStatus commands(int target, std::string_view bytes, std::string& output) {
    if (target < 898)
        return ConvertLegacyAvailableCommands<symbol<Source, CommandTypes::Early>,
                                              detail::ProjectP121CommandPermission>(bytes, output);
    if (target <= 944) return ConvertLegacyAvailableCommands<symbol<Source, CommandTypes::Early>>(bytes, output);
    if (target <= 2168) return ConvertLegacyAvailableCommands<symbol<Source, CommandTypes::BeforePoi>>(bytes, output);
    return ConvertLegacyAvailableCommands<symbol<Source, CommandTypes::Current>>(bytes, output);
}

} // namespace

Delivery animation(ProtocolPair wire, Frame frame, std::uint64_t player) {
    if (frame.body.size() > kAnimateBodyBudget || frame.id != 44) return {Action::Malformed};
    std::string output;
    if (wire.source <= 860) {
        if (!ConvertP121AnimateToP2225(wire.source, frame.body, output, player)) return {Action::Unsupported};
        if (wire.target < 2225) output.pop_back();
        return Delivery::replace(44, output);
    }
    auto prefix = detail::readAnimatePrefix(frame.body);
    if (!prefix || frame.body.size() - *prefix != static_cast<std::size_t>(wire.source >= 2225))
        return {Action::Malformed};
    if (wire.source >= 2225 && static_cast<unsigned char>(frame.body.back()) > 1) return {Action::Unsupported};
    if (wire.target <= 860) {
        detail::PacketCursor in(frame.body);
        const auto action = in.byte();
        const auto runtime = in.var64();
        const auto end = in.offset();
        in.finiteFloat();
        // Older clients already animate local merchant interactions.
        if (runtime == player && action == 1 && in.boolean() && in.readString() == "interact")
            return {Action::Omit};
        packet_adapters::wire::appendVarUInt32(output, 2U * action);
        output.append(frame.body.substr(1, end - 1 + (wire.target >= 859 ? 4 : 0)));
    } else {
        if ((wire.source >= 2225) == (wire.target >= 2225)) return {Action::Pass};
        output.assign(frame.body.substr(0, *prefix));
        if (wire.target >= 2225) output.push_back(0);
    }
    return Delivery::replace(44, output);
}

Delivery aimPresets(Route route, Frame frame, const ItemTable& items, const LegacyAimCatalog* previous,
                    std::shared_ptr<const LegacyAimCatalog>& published) {
    if (route.client >= 924 && (route.host >= 924 || frame.id == 316)) return {Action::Pass};
    if (frame.id == 316) {
        const auto aim = ProjectLegacyAimAssist(route.client, frame.body, previous);
        return aim ? publish(frame, *aim) : Delivery{Action::Omit};
    }
    if (route.client < 766) return {Action::Omit};
    auto update = ProjectLegacyAimPresets(std::min(route.client, 924), frame.body, previous,
        [&](auto name) { return items.ContainsName(name); },
        [&](auto name) { return IsP121VanillaActor(std::min(route.client, 898), name); }, route.host);
    // The first two aim catalogs are grouped. A native append containing new
    // categories cannot be installed as a new group without replacing an
    // existing one. Both stock versions omit this update at spawn.
    if (!update && route.client <= 776) return {Action::Omit};
    if (!update) return {Action::Unsupported};
    published = std::make_shared<const LegacyAimCatalog>(std::move(update->catalog));
    return publish(frame, update->body);
}

Delivery bootstrap(Route route, Frame frame, const ItemTable* items) {
    std::string output;
    switch (frame.id) {
    case 26: case 36: case 43: case 46: case 56: case 303:
        if (route.host <= 924) {
            if (route.client <= 924) return {Action::Pass};
            detail::StartGameCursor in(frame.body);
            if (frame.id == 36) in.var64();
            if (frame.id == 36 || frame.id == 43) in.signed32();
            if (frame.id == 46) in.skip(2);
            std::size_t copied = 0;
            auto position = [&] { return detail::RewriteP924BlockPosForNative(frame.body, in, output, copied); };
            if (!position()) return {Action::Malformed};
            if (frame.id == 43) in.signed32();
            if ((frame.id == 36 || frame.id == 43) && !position()) return {Action::Malformed};
            output.append(frame.body.substr(copied));
            break;
        }
        if (route.client > 924) return {Action::Pass};
        if (!ConvertP2225PositionPacketToP924(frame.id, frame.body, output)) return {Action::Unsupported};
        break;
    case 72:
        if (route.client >= 844) return {Action::Pass};
        if (!ConvertP2225GameRulesToEarlyP121(frame.body, output)) return {Action::Malformed};
        break;
    case 76: {
        const auto result = route.host <= 944 ? commands<CommandTypes::Early>(route.client, frame.body, output)
            : route.host < 2193
            ? commands<CommandTypes::BeforePoi>(route.client, frame.body, output)
            : commands<CommandTypes::Current>(route.client, frame.body, output);
        if (result != P975AvailableCommandsConversionStatus::Converted) return {Action::Unsupported};
        break;
    }
    case 119:
        if (route.client >= 975) return {Action::Pass};
        if (P121ReadinessBit(route.client)) {
            if (!BuildP121ActorDirectory(route.client, output)) return {Action::Unsupported};
        } else output.assign(detail::kP944ActorDirectory, sizeof(detail::kP944ActorDirectory) - 1);
        break;
    case 122:
        if (route.client < 924) {
            if (ConvertP2225ServerBiomesToP121(route.client, frame.body, output) != P944BiomeStatus::Converted)
                return {Action::Unsupported};
        } else if (route.client <= 944) {
            if (ConvertP2225ServerBiomesToP944(frame.body, output) != P944BiomeStatus::Converted)
                return {Action::Unsupported};
        } else if (route.client == 975 && route.host != 975) {
            if (ConvertP2225BiomeDefinitionListToP975(frame.body, output) != P975BiomeStatus::Converted)
                return {Action::Unsupported};
        } else return {Action::Pass};
        break;
    case 198:
        if (ProjectCameraPresets(route.host, route.client, frame.body, output) != CameraPresetsStatus::Converted)
            return {Action::Unsupported};
        break;
    case 302: {
        if (!items) return {Action::Malformed};
        const P975NativeIdentifierPolicy policy{items,
            [](const void* context, P975NativeIdentifierKind kind, std::string_view name) {
                return kind == P975NativeIdentifierKind::Item && static_cast<const ItemTable*>(context)->ContainsName(name);
            }};
        if (route.client < 766) {
            if (!ConvertPreResinTrimData(frame.body, output, policy)) return {Action::Unsupported};
        } else if (ValidateP975NativeBootstrapBody(302, frame.body, policy)) return {Action::Pass};
        else return {Action::Unsupported};
        break;
    }
    case 344: {
        if (route.client >= 944) return {Action::Pass};
        detail::PacketCursor in(frame.body);
        if (in.var32() != 0 || in.var32() != 1) return {Action::Omit};
        in.var64();
        const auto start = in.offset();
        in.signed32();
        const auto end = in.offset();
        in.boolean();
        if (!in.finished()) return {Action::Malformed};
        return Delivery::replace(10, frame.body.substr(start, end - start));
    }
    case 337:
        if (route.client < 924) return {Action::Omit};
        if (route.client > 924) return {Action::Pass};
        if (!ConvertP2225VoxelShapesToP924(frame.body, output)) return {Action::Malformed};
        break;
    default: return {Action::Unsupported};
    }
    return publish(frame, output);
}
} // namespace magicstar::translation
