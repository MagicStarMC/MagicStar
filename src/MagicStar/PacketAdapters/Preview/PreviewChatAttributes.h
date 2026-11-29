#pragma once

#include "MagicStar/PacketAdapters/Preview/PreviewWireModel.h"
#include "MagicStar/PacketAdapters/Common/AvailableCommandsReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225AttributeLayerReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225TextReader.h"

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

struct StringOperandCounter {
    void beginPacket(std::string_view) const {}
    void beginAttributes(std::string_view, std::string_view) const {}
    void endAttributes() const {}

    bool visitAttribute(const detail::EnvironmentAttributeView& attribute) {
        // The validated operand starts with its canonical type varint.
        if (attribute.from.front() == '\3') ++count;
        if (!attribute.to.empty() && attribute.to.front() == '\3') ++count;
        return true;
    }

    std::size_t count = 0;
};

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
    using Error = detail::AttributeLayerReadError;
    const auto layout = source == WireModel::P2225
        ? detail::AttributeOperandLayout::Fixed2225 : detail::AttributeOperandLayout::PreviewWithString;
    implementation::StringOperandCounter operands;
    const auto layer = detail::ReadAttributeLayer(body, layout, operands);
    switch (layer.error) {
    case Error::None:
        summary = {layer.kind, operands.count};
        return {};
    case Error::CapacityExceeded: return implementation::kInputLimit;
    case Error::InvalidKind: return {BodyDisposition::InvalidBody, "invalid attribute layer kind"};
    case Error::InvalidLayerCount: return {BodyDisposition::InvalidBody, "invalid attribute layer count"};
    case Error::InvalidLayerName: return {BodyDisposition::InvalidBody, "invalid attribute layer name"};
    case Error::InvalidLayerContents: return {BodyDisposition::InvalidBody, "invalid attribute layer contents"};
    case Error::InvalidSettings: return {BodyDisposition::InvalidBody, "invalid attribute layer settings"};
    case Error::InvalidAttributes: return {BodyDisposition::InvalidBody, "invalid environment attributes"};
    case Error::InvalidRemovalCount: return {BodyDisposition::InvalidBody, "invalid removed attribute count"};
    case Error::InvalidRemovalName: return {BodyDisposition::InvalidBody, "invalid removed attribute name"};
    case Error::InvalidBodyEnd: return {BodyDisposition::InvalidBody, "invalid attribute layer body end"};
    }
    return {BodyDisposition::InvalidBody, "invalid attribute layer body end"};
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
