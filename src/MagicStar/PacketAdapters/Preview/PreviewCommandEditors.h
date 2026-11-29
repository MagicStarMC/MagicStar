#pragma once

#include "MagicStar/PacketAdapters/Preview/PreviewWireModel.h"
#include "MagicStar/PacketAdapters/Common/AvailableCommandsReader.h"
#include "MagicStar/PacketAdapters/P2225/P2225CommandEditors.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>

namespace magicstar::packet_adapters::preview_command {

using preview_wire::BodyCheck;
using preview_wire::BodyDisposition;
using preview_wire::WireModel;

inline constexpr std::size_t kRequestBodyBudget = 1024 * 1024;

enum class VersionPolicy { ExplicitCommon, ReceiverSelected, Unverified };
enum class EditorPacket { CommandBlockUpdate, StructureBlockUpdate };

struct EditorLayout {
    std::size_t shared_size = 0;
    bool preview_flag = false;
};

struct OutputLayout {
    std::uint32_t message_count = 0;
    std::uint32_t raw_message_count = 0;
};

namespace implementation {

inline constexpr BodyCheck kInputLimit{
    BodyDisposition::CapacityExceeded, "command or editor body exceeds the replay budget"};
inline constexpr BodyCheck kOutputLimit{
    BodyDisposition::CapacityExceeded, "projected command or editor body exceeds the replay budget"};

template <typename VisitMessage>
[[nodiscard]] inline BodyCheck ReadOutput(
    std::string_view body, WireModel source, OutputLayout& layout, VisitMessage&& visitMessage) {
    if (body.size() > kAvailableCommandsBodyBudget) return kInputLimit;
    detail::PacketCursor cursor(body);
    const auto origin = cursor.readString();
    if (origin != "player" && origin != "devconsole" && origin != "test")
        return {BodyDisposition::InvalidBody, "command output origin lacks native 2225 evidence"};

    std::uint32_t rawMessages = 0;
    const auto messages = detail::ReadCommandOutputAfterOrigin(cursor, [&](detail::PacketCursor& message) {
        const auto sharedEnd = message.offset();
        // Preview presence framing follows the existing optional-string model.
        if (source == WireModel::P2259 && message.boolean()) {
            message.string();
            ++rawMessages;
        }
        if (message.valid()) visitMessage(sharedEnd, message.offset());
    });
    if (!messages) return {BodyDisposition::InvalidBody, "invalid command output messages or dataset"};
    layout = {*messages, rawMessages};
    return {};
}

} // namespace implementation

[[nodiscard]] inline BodyCheck InspectRequest(std::string_view body, VersionPolicy& policy) {
    if (body.size() > kRequestBodyBudget) return implementation::kInputLimit;
    const auto version = ReadP2225PlayerCommandVersion(body);
    if (!version || version->empty()) return {BodyDisposition::InvalidBody, "invalid player command request"};

    if (*version == "latest") policy = VersionPolicy::ReceiverSelected;
    else if (IsP2225KnownCommandVersion(*version)) policy = VersionPolicy::ExplicitCommon;
    else policy = VersionPolicy::Unverified;
    return {};
}

[[nodiscard]] inline BodyCheck ProjectRequest(std::string_view body, std::string& output, VersionPolicy& policy) {
    VersionPolicy parsed;
    const auto check = InspectRequest(body, parsed);
    if (!check) return check;
    if (parsed != VersionPolicy::ExplicitCommon)
        return {BodyDisposition::CannotRepresent, "command version lacks a verified shared selection"};
    output = std::string(body);
    policy = parsed;
    return {};
}

[[nodiscard]] inline BodyCheck InspectEditor(
    std::string_view body, EditorPacket packet, WireModel source, EditorLayout& layout) {
    if (body.size() > kRequestBodyBudget) return implementation::kInputLimit;
    detail::PacketCursor cursor(body);
    const auto read = packet == EditorPacket::CommandBlockUpdate
        ? detail::ReadCommandBlockUpdateFields : detail::ReadStructureBlockUpdateFields;
    if (!read(cursor)) return {BodyDisposition::InvalidBody, "invalid editor fields"};

    const auto sharedSize = cursor.offset();
    const bool previewFlag = source == WireModel::P2259 && cursor.boolean();
    if (!cursor.finished()) return {BodyDisposition::InvalidBody, "invalid editor tail or body end"};
    layout = {sharedSize, previewFlag};
    return {};
}

[[nodiscard]] inline BodyCheck ProjectEditor(
    std::string_view body, EditorPacket packet, WireModel source, WireModel target,
    std::string& output, EditorLayout& layout) {
    EditorLayout parsed;
    const auto check = InspectEditor(body, packet, source, parsed);
    if (!check) return check;
    if (parsed.preview_flag)
        return {BodyDisposition::CannotRepresent, "enabled editor flag requires native semantics"};
    const auto markerSize = target == WireModel::P2259 ? 1U : 0U;
    if (parsed.shared_size + markerSize > kRequestBodyBudget) return implementation::kOutputLimit;
    std::string projected(body.substr(0, parsed.shared_size));
    projected.append(markerSize, '\0');
    output = std::move(projected);
    layout = parsed;
    return {};
}

[[nodiscard]] inline BodyCheck InspectOutput(std::string_view body, WireModel source, OutputLayout& layout) {
    return implementation::ReadOutput(body, source, layout, [](std::size_t, std::size_t) {});
}

[[nodiscard]] inline BodyCheck ProjectOutput(
    std::string_view body, WireModel source, WireModel target, std::string& output, OutputLayout& layout) {
    OutputLayout parsed;
    std::size_t tailBegin = 0;
    std::string projected;
    const auto check = implementation::ReadOutput(body, source, parsed, [&](auto sharedEnd, auto messageEnd) {
        projected.append(body.substr(tailBegin, sharedEnd - tailBegin));
        if (target == WireModel::P2259) projected.push_back('\0');
        tailBegin = messageEnd;
    });
    if (!check) return check;
    if (parsed.raw_message_count != 0)
        return {BodyDisposition::CannotRepresent, "raw command output requires native representation"};
    const auto tail = body.substr(tailBegin);
    if (projected.size() + tail.size() > kAvailableCommandsBodyBudget) return implementation::kOutputLimit;
    projected.append(tail);
    output = std::move(projected);
    layout = parsed;
    return {};
}

} // namespace magicstar::packet_adapters::preview_command
