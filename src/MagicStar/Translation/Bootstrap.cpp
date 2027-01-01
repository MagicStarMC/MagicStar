#include "MagicStar/Translation/Bootstrap.h"

#include "MagicStar/PacketAdapters/P120/P622WorldDirectories.h"
#include "MagicStar/PacketAdapters/P120/P649ActorDirectory.h"
#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P2225/P2225CameraPresets.h"
#include "MagicStar/PacketAdapters/P944/P944Actor.h"
#include "MagicStar/PacketAdapters/P944/P944AvailableCommands.h"
#include "MagicStar/PacketAdapters/P975/P975Biome.h"

#include <unordered_set>

namespace magicstar::translation {
using namespace packet_adapters;
namespace {
Delivery publish(Frame input, std::string_view body) {
    return input.body == body ? Delivery{Action::Pass} : Delivery::replace(input.id, body);
}

enum class CommandTypes { BeforeRanges, BeforeCodeBuilder, Early, BeforePoi, Current };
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
    if constexpr (Target == CommandTypes::BeforeRanges || Target == CommandTypes::BeforeCodeBuilder) {
        // v575..671 register VALUE at 4, used by spreadplayers coordinates.
        if (input == 0x100004U) { output = input; return true; }
        if (!detail::ProjectP944CommandSymbol(input, output)) return false;
        if ((output >> 20) != 1) return true;
        const auto type = output & 0xfffffU;
        if (type >= 88) return false; // CodeBuilder parameters arrived in 685.
        if constexpr (Target == CommandTypes::BeforeRanges) {
            // 662 added rational ranges and eight property selector symbols.
            if ((type >= 24 && type < 28) || (type >= 48 && type < 56)) return false;
            if (type >= 56) output -= 12;
            else if (type >= 28) output -= 4;
        }
        return true;
    }
    if constexpr (Target == CommandTypes::Early) return detail::ProjectP944CommandSymbol(input, output);
    if constexpr (Target == CommandTypes::BeforePoi) return detail::P975CommandSymbol(input, output);
    output = input;
    return true;
}

// 819 writes an optional biome ID and four particle densities. The newer
// non-generating directory uses -1 for absent IDs and a neutral snow factor.
Delivery biomes819(int client, Frame frame) {
    if (frame.body.size() > kP944BiomeBodyBudget) return {Action::Malformed};
    detail::PacketCursor in(frame.body);
    const auto count = in.count(in.var32(), 42);
    if (!count || count > 65536) return {Action::Malformed};
    std::string current, spores;
    wire::appendVarUInt32(current, count);
    wire::appendVarUInt32(spores, count);
    std::unordered_set<std::uint16_t> names;
    for (unsigned i = 0; i < count && in.valid(); ++i) {
        const auto index = in.little16();
        if (!names.insert(index).second) return {Action::Malformed};
        const auto name = frame.body.substr(in.offset() - 2, 2);
        const auto id = in.boolean() ? in.readBytes(2) : std::string_view("\xff\xff", 2);
        current.append(name).append(id);
        spores.append(name).append(id);
        auto begin = in.offset();
        for (int j = 0; j < 8; ++j) in.finiteFloat();
        if (!in.valid()) return {Action::Malformed};
        current.append(frame.body.substr(begin, 8)).append(4, '\0');
        current.append(frame.body.substr(begin + 24, 8));
        spores.append(frame.body.substr(begin, 32));
        begin = in.offset();
        in.skip(4);
        in.boolean();
        if (in.boolean()) in.skip(in.count(in.var32(), 2) * 2);
        if (in.boolean()) return {Action::Unsupported};
        current.append(frame.body.substr(begin, in.offset() - begin));
        spores.append(frame.body.substr(begin, in.offset() - begin));
    }
    const auto entries = in.count(in.var32(), 1);
    if (entries > 65536) return {Action::Malformed};
    wire::appendVarUInt32(current, entries);
    wire::appendVarUInt32(spores, entries);
    for (unsigned i = 0; i < entries && in.valid(); ++i) {
        const auto text = in.readString();
        const auto prefix = names.contains(static_cast<std::uint16_t>(i)) && !text.starts_with("minecraft:")
            ? std::string_view("minecraft:") : std::string_view{};
        for (auto* out : {&current, &spores}) {
            wire::appendVarUInt32(*out, static_cast<std::uint32_t>(prefix.size() + text.size()));
            out->append(prefix).append(text);
        }
    }
    if (!in.finished()) return {Action::Malformed};
    std::string validated;
    if (ConvertP2225ServerBiomesToP944(current, validated) != P944BiomeStatus::Converted)
        return {Action::Malformed};
    if (client == 800) return {Action::Pass};
    if (client == 827) return publish(frame, spores);
    if (client < 800 && ConvertP2225ServerBiomesToP121(client, current, validated) != P944BiomeStatus::Converted)
        return {Action::Unsupported};
    return publish(frame, validated);
}

// 819 uses width-dependent enum indices, 16-bit chain references and
// numerical permission levels. Normalize those fields before the shared
// command validator checks all references and projects parameter symbols.
bool expand819Commands(std::string_view body, std::string& result) {
    if (body.size() > kAvailableCommandsBodyBudget) return false;
    detail::PacketCursor in(body);
    std::size_t start{};
    const auto copy = [&] {
        result.append(body.substr(start, in.offset() - start));
        start = in.offset();
    };
    const auto strings = [&] {
        auto count = in.count(in.var32(), 1);
        for (unsigned i = 0; i < count && in.valid(); ++i) in.string();
        return count;
    };
    const auto names = strings();
    strings();
    strings();
    const auto width = names <= 255 ? 1U : names <= 65535 ? 2U : 4U;
    const auto indices = [&](unsigned size) {
        auto count = in.count(in.var32(), size);
        copy();
        for (unsigned i = 0; i < count && in.valid(); ++i) {
            result.append(in.readBytes(size));
            result.append(4 - size, '\0');
        }
        start = in.offset();
    };
    auto enums = in.count(in.var32(), 2);
    for (unsigned i = 0; i < enums && in.valid(); ++i) {
        in.string();
        indices(width);
    }
    auto chains = in.count(in.var32(), 2);
    for (unsigned i = 0; i < chains && in.valid(); ++i) {
        in.string();
        auto count = in.count(in.var32(), 4);
        copy();
        for (unsigned j = 0; j < count && in.valid(); ++j) {
            wire::appendVarUInt32(result, in.little16());
            wire::appendVarUInt32(result, in.little16());
        }
        start = in.offset();
    }
    auto commands = in.count(in.var32(), 11);
    for (unsigned i = 0; i < commands && in.valid(); ++i) {
        in.string(); in.string(); in.skip(2);
        copy();
        const auto permission = in.byte();
        if (permission >= std::size(detail::commandPermissions)) return false;
        const auto level = detail::commandPermissions[permission];
        wire::appendVarUInt32(result, static_cast<std::uint32_t>(level.size()));
        result.append(level);
        start = in.offset();
        in.skip(4);
        indices(2);
        auto overloads = in.count(in.var32(), 2);
        for (unsigned j = 0; j < overloads && in.valid(); ++j) {
            in.boolean();
            auto parameters = in.count(in.var32(), 7);
            for (unsigned k = 0; k < parameters && in.valid(); ++k) {
                in.string(); in.skip(6);
            }
        }
    }
    if (!in.valid()) return false;
    result.append(body.substr(start));
    return result.size() <= kAvailableCommandsBodyBudget;
}

template<CommandTypes Source>
P975AvailableCommandsConversionStatus commands(int target, std::string_view bytes, std::string& output) {
    if (target == 589)
        return ConvertLegacyAvailableCommands<symbol<Source, CommandTypes::BeforeRanges>,
                                              detail::ProjectP121CommandPermission, CommandLayout::Pre594>(bytes, output);
    if (target < 662)
        return ConvertLegacyAvailableCommands<symbol<Source, CommandTypes::BeforeRanges>,
                                              detail::ProjectP121CommandPermission>(bytes, output);
    if (target < 685)
        return ConvertLegacyAvailableCommands<symbol<Source, CommandTypes::BeforeCodeBuilder>,
                                              detail::ProjectP121CommandPermission>(bytes, output);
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
        if (wire.target == 819) {
            // A validated client swing still uses signed VarInt on the 819
            // host. Only 859 and 860 additionally carry the fixed data float.
            if (wire.source < 859) return {Action::Pass};
            return Delivery::replace(44, frame.body.substr(0, frame.body.size() - 4));
        }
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
        if (route.host == 819) {
            detail::PacketCursor in(frame.body);
            const auto count = in.count(in.var32(), 4);
            std::size_t copied{};
            for (unsigned i = 0; i < count && in.valid(); ++i) {
                in.string(); in.boolean();
                switch (in.var32()) {
                case 1: in.boolean(); break;
                case 2: {
                    output.append(frame.body.substr(copied, in.offset() - copied));
                    const auto value = in.var32();
                    for (unsigned shift = 0; shift < 32; shift += 8)
                        output.push_back(static_cast<char>(value >> shift));
                    copied = in.offset();
                    break;
                }
                case 3: in.finiteFloat(); break;
                default: return {Action::Malformed};
                }
            }
            if (!in.finished()) return {Action::Malformed};
            if (route.client < 844) return {Action::Pass};
            output.append(frame.body.substr(copied));
            break;
        }
        if (route.client >= 844) return {Action::Pass};
        if (!ConvertP2225GameRulesToEarlyP121(frame.body, output)) return {Action::Malformed};
        break;
    case 76: {
        std::string expanded;
        if (route.host == 819 && !expand819Commands(frame.body, expanded)) return {Action::Unsupported};
        const auto body = route.host == 819 ? std::string_view(expanded) : frame.body;
        const auto result = route.host <= 944 ? commands<CommandTypes::Early>(route.client, body, output)
            : route.host < 2193
            ? commands<CommandTypes::BeforePoi>(route.client, frame.body, output)
            : commands<CommandTypes::Current>(route.client, frame.body, output);
        if (result != P975AvailableCommandsConversionStatus::Converted) return {Action::Unsupported};
        break;
    }
    case 119:
        if (route.client >= 975) return {Action::Pass};
        if (P120ReadinessBit(route.client)) {
            // 589 through 622 have identical vanilla directories. 630 only
            // changes the order, 649 and 662 have distinct actor sets.
            const auto body = route.client <= 622 ? P622ActorDirectoryBody()
                : route.client == 630 ? P630ActorDirectoryBody() : route.client == 649 ? P649ActorDirectoryBody()
                : route.client == 662 ? P662ActorDirectoryBody() : P671ActorDirectoryBody();
            return body.empty() ? Delivery{Action::Unsupported} : publish(frame, body);
        }
        if (P121ReadinessBit(route.client)) {
            if (!BuildP121ActorDirectory(route.client, output)) return {Action::Unsupported};
        } else output.assign(detail::kP944ActorDirectory, sizeof(detail::kP944ActorDirectory) - 1);
        break;
    case 122:
        if (P120ReadinessBit(route.client)) {
            const auto body = route.client < 662 ? P622BiomeDefinitionBody() : P671BiomeDefinitionBody();
            return body.empty() ? Delivery{Action::Unsupported} : publish(frame, body);
        }
        if (route.host == 819) return biomes819(route.client, frame);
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
        if (route.client < 618) return {Action::Omit}; // Before the typed camera list, clients use local presets.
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
            if (!ConvertPreResinTrimData(frame.body, output, policy, route.client)) return {Action::Unsupported};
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
