#include "MagicStar/Translation/Effects.h"

#include "MagicStar/PacketAdapters/P121/P685Notifications.h"
#include "MagicStar/PacketAdapters/P944/P944Gameplay.h"

namespace magicstar::translation {
using namespace packet_adapters;
namespace {
std::optional<std::string_view> legacyName(int protocol, std::uint32_t id) {
    auto canonical = id;
    if (protocol <= 819) {
        if (auto delta = detail::FindP121RegistryDelta(protocol)) {
            for (const auto& change : delta->changedSoundIds)
                if (change.targetId == id) canonical = change.baseId;
        }
    }
    if (canonical >= p975_sound::names.size() || p975_sound::names[canonical].empty()) return {};
    if (protocol < 975 && LegacyLevelSoundId(protocol, canonical) != id) return {};
    return p975_sound::names[canonical];
}

std::optional<std::uint32_t> extraData(ProtocolPair protocols, std::string_view name,
                                       std::int32_t extra, PacketDirection direction, const BlockMap& blocks) {
    const auto bits = std::bit_cast<std::uint32_t>(extra);
    if (!extra || extra == -1 || name == "splash") return bits;
    if (detail::IsBlockSound(name)) {
        return direction == PacketDirection::ServerToClient ? blocks.toClient(bits) : blocks.toHost(bits);
    }
    if (name == "note") {
        if ((bits & 255) > 24 || (bits >> 8) >= 26) return {};
        if (protocols.target < 944 && bits >= (16U << 8)) {
            if (bits < (20U << 8)) return {};
            return bits - (4U << 8);
        }
        if (protocols.source < 944 && bits >= (16U << 8)) {
            if (bits >= (22U << 8)) return {};
            return bits + (4U << 8);
        }
        return bits;
    }
    if (protocols.source >= 1001 && protocols.target >= 1001 && direction == PacketDirection::ServerToClient)
        return bits;
    return {};
}

Delivery deliver(Frame frame, std::string_view output) {
    return frame.body == output ? Delivery{Action::Pass} : Delivery::replace(frame.id, output);
}

Delivery play(Route route, Frame frame) {
    if (frame.body.size() > kP2225SoundBodyBudget) return {Action::Malformed};
    detail::PacketCursor in(frame.body);
    auto name = in.readString();
    if (name.empty() || name.size() > 4096 || name.find('\0') != std::string_view::npos) return {Action::Malformed};
    in.signed32();
    const auto yStart = in.offset();
    const auto y = route.host <= 924 ? std::bit_cast<std::int32_t>(in.var32()) : in.signed32();
    const auto yEnd = in.offset();
    in.signed32();
    in.finiteFloat();
    in.finiteFloat();
    const auto prefix = in.offset();
    const auto loops = route.host >= 2168 ? in.signed32() : 0;
    const auto bypass = route.host >= 2193 && in.boolean();
    const auto handle = in.offset();
    if (route.host >= 975 && in.boolean()) in.skip(8);
    const auto afterHandle = in.offset();
    if (route.host >= 2193 && in.boolean()) in.finiteFloat();
    if (!in.finished() || loops < -1) return {Action::Malformed};
    std::string output;
    if ((route.host <= 924) != (route.client <= 924)) {
        output.assign(frame.body.substr(0, yStart));
        if (route.client <= 924) detail::AppendP924BlockY(output, y);
        else detail::AppendSignedBlockY(output, std::bit_cast<std::uint32_t>(y));
        output.append(frame.body.substr(yEnd, prefix - yEnd));
    } else output.assign(frame.body.substr(0, prefix));
    if (route.client >= 2168) p975_sound::appendSigned(output, static_cast<std::uint32_t>(loops));
    if (route.client >= 2193) output.push_back(static_cast<char>(bypass));
    if (route.client >= 975) {
        if (route.host >= 975) output.append(frame.body.substr(handle, afterHandle - handle));
        else output.push_back(0);
    }
    if (route.client >= 2193) {
        if (route.host >= 2193) output.append(frame.body.substr(afterHandle));
        else output.push_back(0);
    }
    if (route.client == 2259) output.append(2, 0);
    return deliver(frame, output);
}
} // namespace

Delivery levelSound(Route route, Frame frame, PacketDirection direction, const BlockMap& blocks) {
    if (frame.id != 123 || frame.body.size() > kP2225SoundBodyBudget) return {Action::Malformed};
    const auto protocols = route.direction(direction);
    detail::PacketCursor in(frame.body);
    std::string_view name;
    if (protocols.source >= 1001) name = in.readString();
    else {
        auto sound = legacyName(protocols.source, in.var32());
        if (!sound) return {Action::Omit};
        name = *sound;
    }
    if (!in.valid() || name.empty() || name.size() > 512 || name.find('\0') != std::string_view::npos)
        return {Action::Malformed};
    const auto position = in.offset();
    for (unsigned i = 0; i < 3; ++i) in.finiteFloat();
    const auto extra = in.signed32();
    const auto tail = in.offset();
    in.string();
    in.booleans(2);
    const auto entity = in.offset();
    if (protocols.source >= 786) in.skip(8);
    const auto fire = in.offset();
    if (protocols.source >= 975 && in.boolean())
        for (unsigned i = 0; i < 3; ++i) in.finiteFloat();
    if (!in.finished()) return {Action::Malformed};
    auto mapped = extraData(protocols, name, extra, direction, blocks);
    if (!mapped) return {Action::Omit};
    std::string output;
    if (protocols.target >= 1001) {
        wire::appendVarUInt32(output, static_cast<std::uint32_t>(name.size()));
        output.append(name);
    } else {
        auto id = p975_sound::find(name);
        if (id && protocols.target < 975) id = LegacyLevelSoundId(protocols.target, *id);
        if (!id) return {Action::Omit};
        wire::appendVarUInt32(output, *id);
    }
    output.append(frame.body.substr(position, 12));
    p975_sound::appendSigned(output, *mapped);
    output.append(frame.body.substr(tail, entity - tail));
    if (protocols.target >= 786) {
        if (protocols.source >= 786) output.append(frame.body.substr(entity, 8));
        else output.append(8, '\0');
    }
    if (protocols.target >= 975) {
        if (protocols.source >= 975) output.append(frame.body.substr(fire));
        else output.push_back(0);
    }
    return deliver(frame, output);
}

Delivery effect(Route route, Frame frame, Exchange exchange) {
    std::string output;
    const auto item = [&](auto id) { return exchange.id(id); };
    switch (frame.id) {
    case 25: {
        auto status = ConvertP2225LevelEventForLegacy(frame.body, output,
            [&](auto id) { return exchange.blocks.toClient(id); }, item);
        if (status == P975LevelEventStatus::Unsupported) return {Action::Omit};
        if (status != P975LevelEventStatus::Converted) return {Action::Malformed};
        break;
    }
    case 27: {
        const auto position = route.client < 975 ? ActorEventPosition::Omitted : ActorEventPosition::Optional;
        const auto limit = route.client < 859 ? 78 : route.client < 898 ? 79 : route.client < 975 ? 80 : 81;
        std::string legacy;
        if (route.host == 819) {
            legacy.assign(frame.body);
            legacy.push_back(0); // 819 has no optional effect position.
        }
        if (!ProjectActorEvent(legacy.empty() ? frame.body : std::string_view(legacy), output, position, item, [limit](auto event, auto value) {
                return event <= limit && p975_gameplay::actorEvent(event, value);
            })) return {Action::Omit};
        break;
    }
    case 65: {
        std::string checked;
        if (detail::ProjectP2225LegacyTelemetry(frame.body, 512, item, checked) != P2168TelemetryStatus::Converted)
            return {Action::Omit};
        if (route.client >= 898) return deliver(frame, checked);
        if (!detail::WriteLegacyEvent(checked, output, route.client)) return {Action::Omit};
        break;
    }
    case 86: return play(route, frame);
    case 87: {
        detail::PacketCursor in(frame.body);
        in.string();
        in.booleans(2);
        if (!in.finished()) return {Action::Malformed};
        return deliver(frame, frame.body.substr(0, frame.body.size() - (route.client <= 686 ? 1 : 0)));
    }
    case 142:
        if (!ProjectCompletedItemUse(frame.body, output, item)) return {Action::Omit};
        break;
    default: return {Action::Unsupported};
    }
    return deliver(frame, output);
}

} // namespace magicstar::translation
