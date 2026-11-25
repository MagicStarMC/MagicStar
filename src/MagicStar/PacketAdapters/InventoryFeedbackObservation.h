#pragma once

#include "MagicStar/PacketAdapters/p2225_stack_response_reader.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace magicstar::packet_adapters {

struct InventoryResponseObservation {
    struct Entry {
        std::int32_t request_id;
        std::uint8_t status;
    };

    std::array<Entry, 16> entries{};
    std::uint32_t captured = 0;
    std::uint32_t total = 0;
};

[[nodiscard]] inline std::optional<InventoryResponseObservation>
ReadInventoryResponseObservation(std::string_view native) {
    using detail::P2225StackResponseRead;
    struct Visitor : detail::P2225StackResponseValidation {
        InventoryResponseObservation& observed;

        void BeginBatch(std::uint32_t count) const { observed.total = count; }
        void Response(std::string_view status_and_request_id, std::optional<std::uint32_t>) const {
            if (observed.captured == observed.entries.size()) return;
            detail::P2225InventoryCursor cursor(status_and_request_id);
            const auto status = cursor.byte();
            observed.entries[observed.captured++] = {cursor.signed32(), status};
        }
    };

    InventoryResponseObservation observed;
    if (detail::ReadP2225StackResponse(native, Visitor{{}, observed}) != P2225StackResponseRead::Valid)
        return std::nullopt;
    return observed;
}

struct InventoryUpdateObservation {
    std::uint32_t window;
    std::uint32_t slot_or_count;
};

// Senders pass a body that already completed the target's full validation.
[[nodiscard]] inline std::optional<InventoryUpdateObservation>
ReadSentInventoryUpdateObservation(std::uint32_t packet_id, std::string_view projected) {
    if (packet_id != 49 && packet_id != 50) return std::nullopt;
    detail::P2225InventoryCursor cursor(projected);
    const auto window = packet_id == 49 ? cursor.var32() : cursor.byte();
    const auto slot_or_count = cursor.var32();
    if (!cursor.valid()) return std::nullopt;
    return InventoryUpdateObservation{window, slot_or_count};
}

} // namespace magicstar::packet_adapters
