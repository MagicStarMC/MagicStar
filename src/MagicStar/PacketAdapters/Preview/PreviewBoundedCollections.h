#pragma once

#include "MagicStar/PacketAdapters/Preview/PreviewWireModel.h"
#include "MagicStar/PacketAdapters/P2225/P2225Collections.h"
#include "MagicStar/PacketAdapters/P2225/P2225Diagnostics.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters::preview_collections {

using preview_wire::BodyCheck;
using preview_wire::BodyDisposition;
using preview_wire::WireModel;

inline constexpr std::size_t kBodyBudget = 1024 * 1024;

namespace implementation {

inline constexpr BodyCheck kInputLimit{
    BodyDisposition::CapacityExceeded, "bounded collection body exceeds the replay budget"};

// These packets have the same layout with stricter count limits in the preview.
[[nodiscard]] inline WireModel ProjectionLimits(WireModel source, WireModel target) {
    return source == WireModel::P2259 ? source : target;
}

} // namespace implementation

[[nodiscard]] inline BodyCheck InspectEmotes(std::string_view body, WireModel source, P2225EmoteList& layout) {
    if (body.size() > kBodyBudget) return implementation::kInputLimit;
    const auto emotes = ReadP2225EmoteList(body);
    if (!emotes) return {BodyDisposition::InvalidBody, "invalid EmoteList body"};
    if (source == WireModel::P2259 && emotes->emote_count > 6)
        return {BodyDisposition::CapacityExceeded, "2259 limits EmoteList to 6 entries"};
    layout = *emotes;
    return {};
}

[[nodiscard]] inline BodyCheck ProjectEmotes(
    std::string_view body, WireModel source, WireModel target, std::string& output, P2225EmoteList& layout) {
    P2225EmoteList parsed;
    const auto check = InspectEmotes(body, implementation::ProjectionLimits(source, target), parsed);
    if (!check) return check;
    output = std::string(body);
    layout = parsed;
    return {};
}

[[nodiscard]] inline BodyCheck InspectFog(std::string_view body, WireModel source, std::uint32_t& count) {
    if (body.size() > kBodyBudget) return implementation::kInputLimit;
    const auto fog = ReadP2225FogStackCount(body);
    if (!fog) return {BodyDisposition::InvalidBody, "invalid PlayerFog body"};
    if (source == WireModel::P2259 && *fog > 16)
        return {BodyDisposition::CapacityExceeded, "2259 limits PlayerFog to 16 entries"};
    count = *fog;
    return {};
}

[[nodiscard]] inline BodyCheck ProjectFog(
    std::string_view body, WireModel source, WireModel target, std::string& output, std::uint32_t& count) {
    std::uint32_t parsed;
    const auto check = InspectFog(body, implementation::ProjectionLimits(source, target), parsed);
    if (!check) return check;
    output = std::string(body);
    count = parsed;
    return {};
}

[[nodiscard]] inline BodyCheck InspectDiagnostics(
    std::string_view body, WireModel source, P2225DiagnosticsCounts& layout) {
    if (body.size() > kBodyBudget) return implementation::kInputLimit;
    const auto counts = ReadP2225DiagnosticsCounts(body);
    if (!counts) return {BodyDisposition::InvalidBody, "invalid ServerboundDiagnostics body"};
    if (source == WireModel::P2259 && counts->memory_categories > 111)
        return {BodyDisposition::CapacityExceeded, "2259 limits diagnostics to 111 memory categories"};
    // This bound was observed on the fixed backend as well as specified for the preview.
    if (counts->whisker_scopes > 33)
        return {BodyDisposition::CapacityExceeded, "diagnostics are limited to 33 Whisker Scopes"};
    layout = *counts;
    return {};
}

[[nodiscard]] inline BodyCheck ProjectDiagnostics(
    std::string_view body, WireModel source, WireModel target, std::string& output, P2225DiagnosticsCounts& layout) {
    P2225DiagnosticsCounts parsed;
    const auto check = InspectDiagnostics(body, implementation::ProjectionLimits(source, target), parsed);
    if (!check) return check;
    output = std::string(body);
    layout = parsed;
    return {};
}

} // namespace magicstar::packet_adapters::preview_collections
