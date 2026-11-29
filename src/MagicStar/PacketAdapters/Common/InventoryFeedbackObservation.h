#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225StackResponseReader.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace magicstar::packet_adapters {

inline constexpr std::size_t kInventoryObservationEntryLimit = 16;
inline constexpr std::size_t kInventoryRequestBodyObservationLimit = 1024;

// Packet 147 with both subclient IDs zero is sufficient for the isolated
// workstation comparison. Never collect prefixes of larger requests.
[[nodiscard]] inline std::string_view InspectInventoryRequestBody(std::string_view frame) {
    std::size_t offset = 0;
    const auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (header != 147 || frame.size() - offset > kInventoryRequestBodyObservationLimit) return {};
    return frame.substr(offset);
}

// A fresh instance belongs to one prepare/commit attempt. The receive path
// publishes it only when that entire frame is handed to BDS.
struct InventoryRequestObservation {
    std::array<std::int32_t, kInventoryObservationEntryLimit> request_ids{};
    std::uint32_t total = 0;
    std::uint32_t packet_id = 0;

    void Record(std::int32_t requestId) noexcept {
        if (total < request_ids.size()) request_ids[total] = requestId;
        ++total;
    }

    [[nodiscard]] std::span<const std::int32_t> captured() const noexcept {
        return std::span{request_ids}.first(std::min<std::size_t>(total, request_ids.size()));
    }
};

struct InventoryResponseObservation {
    struct Entry {
        std::int32_t request_id;
        std::uint8_t status;
    };

    std::array<Entry, kInventoryObservationEntryLimit> entries{};
    std::uint32_t captured = 0;
    std::uint32_t total = 0;
};

[[nodiscard]] inline std::optional<InventoryResponseObservation>
ReadInventoryResponseObservation(std::string_view native) {
    using detail::P2225StackResponseRead;
    struct Visitor : detail::P2225StackResponseValidation {
        InventoryResponseObservation& observed;

        static P2225StackResponseRead CheckContainer(std::uint8_t container) {
            // Observation reads the fixed backend's names, including native-only containers.
            return container <= 70 ? P2225StackResponseRead::Valid : P2225StackResponseRead::Unsupported;
        }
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
