#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/Preview/PreviewInventoryModel.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters::preview_inventory {

using preview_wire::BodyCheck;
using preview_wire::BodyDisposition;
using preview_wire::WireModel;

enum class PublicationPacket : unsigned {
    InventoryContent = 49,
    InventorySlot = 50,
    StackResponse = 148,
    ContainerCleanup = 317,
};

struct PublicationSummary {
    std::array<bool, 256> names{};
    std::size_t container_count = 0;
    std::size_t dynamic_id_count = 0;
    std::size_t zero_dynamic_id_count = 0;
};

namespace implementation {

inline void RecordContainer(PublicationSummary& summary, const P2225FullContainerNameView& container) {
    ++summary.container_count;
    if (container.dynamic_id) {
        ++summary.dynamic_id_count;
        if (*container.dynamic_id == 0) ++summary.zero_dynamic_id_count;
    }
    summary.names[container.name] = true;
}

[[nodiscard]] inline bool UsesNameAbove(const PublicationSummary& summary, std::uint8_t bound) {
    for (std::size_t name = std::size_t{bound} + 1; name < summary.names.size(); ++name)
        if (summary.names[name]) return true;
    return false;
}

struct StackContainers : detail::P2225StackResponseValidation {
    explicit StackContainers(PublicationSummary& summary) : summary(summary) {}

    static detail::P2225StackResponseRead CheckContainer(std::uint8_t) {
        // Apply the model's source and target limits after a complete read.
        return detail::P2225StackResponseRead::Valid;
    }

    void Container(const P2225FullContainerNameView& name, std::uint32_t) const {
        RecordContainer(summary, name);
    }

    PublicationSummary& summary;
};

[[nodiscard]] inline bool ReadPublication(
    PublicationPacket packet, std::string_view body, PublicationSummary& summary) {
    switch (packet) {
    case PublicationPacket::InventoryContent: {
        using Status = P2225InventoryConversionStatus;
        detail::P2225InventoryCursor cursor(body);
        const auto read = detail::VisitP2225InventoryContent(
            cursor, [](std::uint32_t, std::uint32_t) { return Status::Converted; },
            [](const P2225ItemInstanceNewView&) { return Status::Converted; },
            [&](const P2225FullContainerNameView& container) {
                RecordContainer(summary, container);
                return Status::Converted;
            });
        return read == Status::Converted && cursor.finished();
    }
    case PublicationPacket::InventorySlot: {
        P2225InventorySlotView slot;
        if (!ReadP2225InventorySlot(body, slot)) return false;
        if (slot.container) RecordContainer(summary, *slot.container);
        return true;
    }
    case PublicationPacket::StackResponse:
        return detail::ReadP2225StackResponse(body, StackContainers{summary}) == detail::P2225StackResponseRead::Valid;
    case PublicationPacket::ContainerCleanup: {
        detail::P2225InventoryCursor cursor(body);
        return detail::VisitP2225ContainerCleanup(cursor, [&](const P2225FullContainerNameView& container) {
            RecordContainer(summary, container);
        });
    }
    }
    return false;
}

[[nodiscard]] inline BodyCheck CheckPublication(
    std::string_view body, PublicationPacket packet, WireModel source, WireModel target,
    PublicationSummary& parsed) {
    constexpr std::size_t preview_cleanup_limit = 1000;
    if (body.size() > kP2225InventoryBodyBudget)
        return {BodyDisposition::CapacityExceeded, "inventory publication body exceeds the replay budget"};
    // Use the verified 2225 field widths until a matching preview writer is available.
    if (!ReadPublication(packet, body, parsed))
        return {BodyDisposition::InvalidBody, "invalid or unsupported inventory publication body"};
    if (UsesNameAbove(parsed, LastSourceContainer(source)))
        return {BodyDisposition::InvalidBody, "container name is outside the source release"};
    if (source != target && UsesNameAbove(parsed, kLastSharedContainer))
        return {BodyDisposition::CannotRepresent, "container name is outside the shared range 0..66"};
    if (packet == PublicationPacket::ContainerCleanup && parsed.container_count > preview_cleanup_limit &&
        (source == WireModel::P2259 || target == WireModel::P2259))
        return {BodyDisposition::CapacityExceeded, "container cleanup exceeds the preview limit of 1000 entries"};
    return {};
}

} // namespace implementation

[[nodiscard]] inline BodyCheck InspectPublication(
    std::string_view body, PublicationPacket packet, WireModel source, PublicationSummary& summary) {
    PublicationSummary parsed;
    const auto check = implementation::CheckPublication(body, packet, source, source, parsed);
    if (check) summary = parsed;
    return check;
}

[[nodiscard]] inline BodyCheck ProjectPublication(
    std::string_view body, PublicationPacket packet, WireModel source, WireModel target,
    std::string& output, PublicationSummary& summary) {
    PublicationSummary parsed;
    const auto check = implementation::CheckPublication(body, packet, source, target, parsed);
    if (!check) return check;
    output = std::string(body);
    summary = parsed;
    return check;
}

} // namespace magicstar::packet_adapters::preview_inventory
