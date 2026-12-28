#include "MagicStar/Translation/Controls.h"
#include "MagicStar/PacketAdapters/Common/BootstrapControl.h"
#include "MagicStar/PacketAdapters/Common/StartGameSnapshot.h"
#include "MagicStar/PacketAdapters/P121/P121Gameplay.h"
#include "MagicStar/PacketAdapters/P2168/P2168PlayerChat.h"
#include "MagicStar/PacketAdapters/P2225/P2225Emote.h"
#include "MagicStar/PacketAdapters/P2225/P2225LocatorBar.h"
#include "MagicStar/PacketAdapters/P2225/P2225PlayerMovement.h"

namespace magicstar::translation {
using namespace packet_adapters;

namespace {
Delivery movePlayer(ProtocolPair pair, Frame frame) {
    const bool classic = pair.source <= 1001;
    if (classic == (pair.target <= 1001)) return {Action::Pass};
    std::string result;
    const auto status = classic ? convertP1001MovePlayerBodyToP2225(frame.body, result)
                                : convertP2225MovePlayerToP1001(frame.body, result);
    if (status != PlayerMovementConversionStatus::Converted)
        return {status == PlayerMovementConversionStatus::Malformed ? Action::Malformed : Action::Unsupported};
    return Delivery::replace(19, result);
}

Delivery predictionCorrection(int client, std::string_view body) {
    if (client >= 827) return {Action::Pass};
    detail::PacketCursor in(body);
    const auto type = in.byte();
    if (type > 1) return {Action::Malformed};
    for (unsigned i = 0; i < 6; ++i) in.finiteFloat();
    const auto positionEnd = in.offset();
    in.finiteFloat();
    in.finiteFloat();
    const auto rotationEnd = in.offset();
    const auto velocity = in.boolean();
    if (velocity) in.finiteFloat();
    const auto ground = in.offset();
    in.boolean();
    in.var64();
    if (!in.finished()) return {Action::Malformed};

    // Before 827 only vehicle corrections carry rotation. 685/686 also
    // predate vehicle angular velocity, including its presence byte.
    if (type == 1 && client >= 712) return {Action::Pass};
    if (velocity) return {Action::Unsupported};
    std::string projected(body.substr(0, type == 1 ? rotationEnd : positionEnd));
    projected.append(body.substr(ground));
    return Delivery::replace(161, projected);
}

Delivery location(Route route, std::string_view body) {
    if (route.client < 800) return {Action::Omit};
    detail::PacketCursor in(body);
    auto type = route.host <= 1001 ? in.little32() : 0U;
    const auto actor = in.signed64();
    if (route.host >= 2168) {
        type = in.var32();
        const auto tag = in.signed32();
        if (tag != static_cast<int>(type) && !(route.host == 2168 && tag == 0)) return {Action::Malformed};
    }
    if (type > 1 || !in.valid()) return {Action::Malformed};
    const auto coordinates = in.offset();
    if (!type) for (unsigned i = 0; i < 3; ++i) in.finiteFloat();
    if (!in.finished()) return {Action::Malformed};
    detail::StartGameWriter out;
    if (route.client <= 1001) out.little32(type);
    out.varSigned64(actor);
    if (route.client >= 2168) {
        out.varUInt32(type);
        out.varSigned32(route.client == 2168 ? 0 : static_cast<int>(type));
    }
    out.bytes.append(body.substr(coordinates));
    if (out.bytes == body) return {Action::Pass};
    return Delivery::replace(326, out.bytes);
}
} // namespace

bool knownRequest(Route route, std::uint32_t id) {
    if (P121ReadinessBit(route.client))
        return ClassifyP121ClientPacket(route.client, id) != P975ClientRoute::Discard;
    if (route.client <= 975)
        return ClassifyP975ClientPacket(route.client, id) != P975ClientRoute::Discard;
    switch (id) {
    case 78: case 90: case 132: case 156: case 322: case 332: case 343:
        return true;
    default:
        return ClassifyP975ClientPacket(id) != P975ClientRoute::Discard;
    }
}

Delivery playerControl(Route route, Frame frame, std::uint64_t player) {
    if (!player) return {Action::Omit};
    const auto body = frame.body;
    std::string result;
    switch (frame.id) {
    case 9:
        if (P121ReadinessBit(route.client)) {
            if (!ConvertP121TextToP2225(route.client, body, result) || !ValidateP2168PlayerChat(result))
                return {Action::Omit};
        } else return {ValidateP2168PlayerChat(body) ? Action::Pass : Action::Omit};
        break;
    case 19: {
        std::size_t offset{};
        if (wire::readVarUInt<std::uint64_t>(body, offset) != player) return {Action::Omit};
        return movePlayer({route.client, route.host}, frame);
    }
    case 33:
        if (route.client >= 898) return {ValidatePlayerInteract(body, player) ? Action::Pass : Action::Omit};
        if (!ConvertP121InteractToP2225(body, result, player)) return {Action::Omit};
        break;
    case 36:
        if (route.client > 924)
            return {ValidateP975PlayerRequest(frame.id, body, player) ? Action::Pass : Action::Omit};
        if (!ConvertP924PlayerActionToP2225(route.client, body, result, player)) return {Action::Omit};
        break;
    case 45: case 113: case 312:
        return {ValidateAnnouncedPlayerRequest(frame.id, body, player) ? Action::Pass : Action::Omit};
    case 56:
        if (route.client <= 924) {
            if (!ConvertP924BlockActorToP2225(body, result)) return {Action::Omit};
        } else if (route.client <= 1001) {
            if (ConvertP975BlockActorDataToP2225(body, result) != P975BlockActorStatus::kConverted)
                return {Action::Omit};
        } else return {Action::Pass};
        break;
    case 77:
        if (route.client >= 898)
            return {ValidateP975PlayerRequest(frame.id, body, player) ? Action::Pass : Action::Omit};
        if (!ConvertP121CommandRequestToP2225(body, result)) return {Action::Omit};
        break;
    case 138:
        if (route.client > 712)
            return {ValidateP975PlayerRequest(frame.id, body, player) ? Action::Pass : Action::Omit};
        if (!ConvertP712EmoteToP2225(body, player, result)) return {Action::Omit};
        break;
    default: return {Action::Unsupported};
    }
    return Delivery::replace(frame.id, result);
}

Delivery notification(Route route, Frame frame) {
    const auto body = frame.body;
    std::string result;
    switch (frame.id) {
    case 9:
        if (P121ReadinessBit(route.client)) {
            if (!ConvertP2225TextToP121(route.client, body, result)) return {Action::Omit};
        } else if (route.client == 2259) {
            auto parsed = detail::ReadText(body, detail::TextLayout::Fixed2225);
            if (!parsed) return {Action::Malformed};
            if (!parsed->queue_offset) return {Action::Pass};
            result.assign(body);
            result.insert(*parsed->queue_offset, 1, '\0');
        } else return {Action::Pass};
        break;
    case 19: return movePlayer({route.host, route.client}, frame);
    case 28:
        if (route.client >= 898) return {Action::Pass};
        if (!ConvertP2225MobEffectToP121(route.client, body, result)) return {Action::Omit};
        break;
    case 38: {
        if ((route.host < 2193) == (route.client < 2193)) return {Action::Pass};
        detail::PacketCursor in(body);
        in.vars(2);
        const auto start = in.offset();
        const auto mask = in.var64();
        if (!in.finished()) return {Action::Malformed};
        result.assign(body.substr(0, start));
        if (route.host < 2193) {
            if (mask & 1U) return {Action::Omit};
            binary::appendVarUInt(result, mask >> 1);
        } else {
            if (mask > (UINT64_MAX >> 1)) return {Action::Omit};
            binary::appendVarUInt(result, mask << 1);
        }
        break;
    }
    case 61:
        if (route.client >= 712) return {Action::Pass};
        if (!ConvertP2225ChangeDimensionToP686(body, result)) return {Action::Malformed};
        break;
    case 79:
        if (route.client >= 898) return {Action::Pass};
        if (!ConvertP2225CommandOutputToP121(body, result)) return {Action::Omit};
        break;
    case 88: {
        if (route.client >= 712) return {Action::Pass};
        detail::PacketCursor in(body);
        in.signed32();
        in.string();
        for (unsigned i = 0; i < 3; ++i) in.signed32();
        in.string();
        in.string();
        const auto end = in.offset();
        in.string();
        if (!in.finished()) return {Action::Malformed};
        result.assign(body.substr(0, end));
        break;
    }
    case 138:
        if (route.client > 712) return {Action::Pass};
        if (!ConvertP2225EmoteToP712(body, result)) return {Action::Omit};
        break;
    case 161: return predictionCorrection(route.client, body);
    case 308:
        if (route.client >= 786) return {Action::Pass};
        if (!ConvertP2225SetHudToP776(body, result)) return {Action::Malformed};
        break;
    case 326: return location(route, body);
    case 341:
        if (route.client < 944) return {Action::Omit};
        if (route.client > 944) return {Action::Pass};
        if (!ConvertP2225LocatorBarToP944(body, result)) return {Action::Omit};
        break;
    default: return {Action::Unsupported};
    }
    return Delivery::replace(frame.id, result);
}
} // namespace magicstar::translation
