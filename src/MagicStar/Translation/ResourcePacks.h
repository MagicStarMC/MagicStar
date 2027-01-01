#pragma once

#include "MagicStar/PacketAdapters/P121/P121Bootstrap.h"
#include "MagicStar/Translation/Route.h"

namespace magicstar::translation {

inline Delivery packInfo(Route route, std::string_view body) {
    using namespace packet_adapters;
    const auto view = ReadResourcePacksInfo(body, route.host <= 1001
        ? PackCountEncoding::Little16 : PackCountEncoding::VarUInt);
    if (!view) return {Action::Malformed};
    if (view->pack_count > 65535) return {Action::Unsupported};
    std::string result;
    if (route.client < 766) {
        if (detail::WriteP121LegacyResourcePacksInfo(route.client, *view, result) !=
            ResourcePackConversionStatus::Converted) return {Action::Unsupported};
    } else {
        result.assign(body.substr(0, view->count_offset));
        if (route.client < 818) result.erase(3, 1);
        if (route.client <= 1001) {
            result.push_back(static_cast<char>(view->pack_count));
            result.push_back(static_cast<char>(view->pack_count >> 8));
        } else wire::appendVarUInt32(result, view->pack_count);
        result.append(body.substr(view->packs_offset));
    }
    return Delivery::replace(6, result);
}

inline Delivery packStack(Route route, std::string_view body) {
    using namespace packet_adapters;
    if (route.host == 819) {
        // Only an empty behavior stack can be dropped on newer clients.
        if (body.size() < 2 || body.size() > kResourcePackBodyBudget || body[1] != 0)
            return {Action::Unsupported};
        std::string current(body);
        current.erase(1, 1);
        if (!ReadResourcePackStack(current)) return {Action::Malformed};
        if (route.client >= 898) return Delivery::replace(7, current);
        if (route.client < 671) return Delivery::replace(7, body.substr(0, body.size() - 1));
        return {Action::Pass};
    }
    if (!ReadResourcePackStack(body)) return {Action::Malformed};
    if (route.client >= 898) return {Action::Pass};
    std::string result(body);
    result.insert(1, 1, '\0'); // Empty behavior-pack stack on the older wire.
    if (route.client < 671) result.pop_back(); // No IncludeEditorPacks yet.
    return Delivery::replace(7, result);
}

inline Action packResponse(Route route, std::string& frame) {
    using namespace packet_adapters;
    if (route.client <= 1001) {
        std::string result;
        if (ConvertP975ResourcePackResponseFrameToP2225(frame, result) != ResourcePackConversionStatus::Converted)
            return Action::Malformed;
        if (route.host <= 1001) return Action::Pass;
        frame.swap(result);
        return Action::Replace;
    }
    const auto source = Frame::primary(frame);
    if (!source) return Action::Malformed;
    const auto response = ReadResourcePackResponse(source->body);
    if (!response) return Action::Malformed;
    if (route.host >= 2168) return Action::Pass;
    detail::ResourcePackCursor cursor(source->body);
    cursor.var32();
    cursor.string();
    const auto count = *response == 1 ? cursor.var32() : 0;
    if (count > 65535) return Action::Unsupported;
    std::string result(1, static_cast<char>(*response + 1));
    result.push_back(static_cast<char>(count));
    result.push_back(static_cast<char>(count >> 8));
    result.append(source->body.substr(cursor.offset()));
    frame = Frame::encode(8, result);
    return Action::Replace;
}

} // namespace magicstar::translation
