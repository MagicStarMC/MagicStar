#pragma once

#include "MagicStar/PacketAdapters/PreviewWireModel.h"
#include "MagicStar/PacketAdapters/available_commands_reader.h"
#include "MagicStar/PacketAdapters/p2168_attribute_layer.h"
#include "MagicStar/PacketAdapters/p2225_text_reader.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace magicstar::packet_adapters::preview_presentation {

using preview_wire::BodyCheck;
using preview_wire::BodyDisposition;
using preview_wire::WireModel;
using TextSummary = detail::TextView;

struct AttributeLayerSummary {
    std::uint32_t kind = 0;
    std::size_t string_operands = 0;
};

namespace implementation {

inline constexpr BodyCheck kInputLimit{
    BodyDisposition::CapacityExceeded, "Text or attribute layer body exceeds the replay budget"};

} // namespace implementation

[[nodiscard]] inline BodyCheck InspectText(std::string_view body, WireModel source, TextSummary& summary) {
    if (body.size() > kAvailableCommandsBodyBudget) return implementation::kInputLimit;
    const auto layout = source == WireModel::P2225
        ? detail::TextLayout::Fixed2225 : detail::TextLayout::PreviewWithQueue;
    const auto parsed = detail::ReadText(body, layout);
    if (!parsed) return {BodyDisposition::InvalidBody, "invalid Text body"};
    summary = *parsed;
    return {};
}

[[nodiscard]] inline BodyCheck ProjectText(
    std::string_view body, WireModel source, WireModel target, std::string& output, TextSummary& summary) {
    TextSummary parsed;
    const auto check = InspectText(body, source, parsed);
    if (!check) return check;
    if (target == WireModel::P2225 && parsed.queued)
        return {BodyDisposition::CannotRepresent, "queued Text cannot be represented in 2225"};
    if (parsed.queue_offset && source == WireModel::P2225 && target == WireModel::P2259 &&
        body.size() == kAvailableCommandsBodyBudget)
        return {BodyDisposition::CapacityExceeded, "projected Text exceeds the replay budget"};

    std::string projected(body);
    if (parsed.queue_offset && source != target) {
        // The new flag defaults to immediate display for the parameterized variant.
        if (target == WireModel::P2259) projected.insert(*parsed.queue_offset, 1, '\0');
        else projected.erase(*parsed.queue_offset, 1);
    }
    output = std::move(projected);
    summary = parsed;
    return {};
}

[[nodiscard]] inline BodyCheck InspectAttributeLayer(
    std::string_view body, WireModel source, AttributeLayerSummary& summary) {
    using namespace detail;
    if (body.size() > kAttributeLayerBodyBudget) return implementation::kInputLimit;
    const auto layout = source == WireModel::P2225
        ? AttributeOperandLayout::Fixed2225 : AttributeOperandLayout::PreviewWithString;
    P2225InventoryCursor cursor(body);
    const auto kind = cursor.var32();
    if (!cursor.valid() || kind > 3) return {BodyDisposition::InvalidBody, "invalid attribute layer kind"};

    std::size_t stringOperands = 0;
    const auto collect = [&](const EnvironmentAttributeView& attribute) {
        // A validated operand starts with its canonical type varint.
        if (attribute.from.front() == '\3') ++stringOperands;
        if (!attribute.to.empty() && attribute.to.front() == '\3') ++stringOperands;
        return true;
    };
    if (kind == 0) {
        const auto count = cursor.var32();
        if (count > kAttributeLayerCountLimit || !cursor.countFits(count, 13))
            return {BodyDisposition::InvalidBody, "invalid attribute layer count"};
        for (std::uint32_t index = 0; index < count; ++index) {
            if (!ReadAttributeName(cursor)) return {BodyDisposition::InvalidBody, "invalid attribute layer name"};
            cursor.var32();  // Dimension.
            if (!ReadAttributeLayerSettings(cursor) || !ReadEnvironmentAttributes(cursor, layout, collect))
                return {BodyDisposition::InvalidBody, "invalid attribute layer contents"};
        }
    } else {
        if (!ReadAttributeName(cursor)) return {BodyDisposition::InvalidBody, "invalid attribute layer name"};
        cursor.var32();  // Dimension.
        if (kind == 1 && !ReadAttributeLayerSettings(cursor))
            return {BodyDisposition::InvalidBody, "invalid attribute layer settings"};
        if (kind == 2 && !ReadEnvironmentAttributes(cursor, layout, collect))
            return {BodyDisposition::InvalidBody, "invalid environment attributes"};
        if (kind == 3) {
            const auto count = cursor.var32();
            if (count > kAttributeCountLimit || !cursor.countFits(count, 1))
                return {BodyDisposition::InvalidBody, "invalid removed attribute count"};
            for (std::uint32_t index = 0; index < count; ++index) {
                if (!ReadAttributeName(cursor)) return {BodyDisposition::InvalidBody, "invalid removed attribute name"};
            }
        }
    }
    if (!cursor.finished()) return {BodyDisposition::InvalidBody, "invalid attribute layer body end"};
    summary = {kind, stringOperands};
    return {};
}

[[nodiscard]] inline BodyCheck ProjectAttributeLayer(
    std::string_view body, WireModel source, WireModel target, std::string& output, AttributeLayerSummary& summary) {
    AttributeLayerSummary parsed;
    const auto check = InspectAttributeLayer(body, source, parsed);
    if (!check) return check;
    if (target == WireModel::P2225 && parsed.string_operands != 0)
        return {BodyDisposition::CannotRepresent, "string attributes cannot be represented in 2225"};
    output = std::string(body);
    summary = parsed;
    return {};
}

} // namespace magicstar::packet_adapters::preview_presentation
