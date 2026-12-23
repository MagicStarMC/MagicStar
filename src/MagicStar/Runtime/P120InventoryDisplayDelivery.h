#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/Runtime/P120MainInventoryDisplayState.h"

namespace magicstar {

[[nodiscard]] constexpr bool IsP120BoundInventoryDisplayPacket(std::uint32_t packetId) noexcept {
    return packetId == 31 || packetId == 32 || packetId == 49 || packetId == 50;
}

template<class Binding, class Mode>
struct P120InventoryDisplaySelection {
    const Binding* binding = nullptr;
    P120MainInventoryDisplayState* state = nullptr; // Touch only while the caller lock is held.
    std::uint64_t runtimeId = 0;
    Mode mode{};

    [[nodiscard]] constexpr explicit operator bool() const noexcept {
        return binding && state && runtimeId != 0;
    }

    friend constexpr bool operator==(const P120InventoryDisplaySelection&,
                                     const P120InventoryDisplaySelection&) = default;
};

enum class P120InventoryDisplayDelivery { Ignored, Unrepresentable, Submitted };

// lookup is invoked only under the retained-connection lock. It must check
// that exact peer, generation, native authentication and original registry.
// The writer handles only the explicit mode published by that generation.
template<class Lookup, class Full, class Slot, class Equipment, class Submit>
[[nodiscard]] inline P120InventoryDisplayDelivery DeliverP120BoundInventoryDisplay(
    std::mutex& mutex, std::uint32_t packetId, std::string_view body, Lookup lookup,
    Full writeFull, Slot writeSlot, Equipment writeEquipment, Submit submit) {
    using namespace packet_adapters;
    using Result = P120InventoryDisplayDelivery;
    if (!IsP120BoundInventoryDisplayPacket(packetId)) return Result::Ignored;
    const bool full = packetId == 49;
    const bool slot = packetId == 50;
    const bool main = full || slot;
    std::optional<std::uint32_t> window;
    if (full) {
        std::size_t offset = 0;
        window = wire::readVarUInt<std::uint32_t>(body, offset);
    } else if (slot && !body.empty()) {
        window = static_cast<std::uint8_t>(body.front());
    }
    if (main && window && *window != 0) return Result::Ignored; // Never change another window's baseline.

    decltype(lookup()) selected{};
    std::optional<std::uint64_t> ticket;
    {
        std::scoped_lock lock(mutex);
        selected = lookup();
        if (!selected) return Result::Ignored;
        if (main) {
            ticket = selected.state->reserve(full);
            if (!ticket) return Result::Ignored;
        }
    }

    std::string projected;
    const auto status = full ? writeFull(body, projected, selected.binding, selected.mode)
        : slot ? writeSlot(body, projected, selected.binding, selected.mode)
               : writeEquipment(packetId, body, projected, selected.binding, selected.runtimeId, selected.mode);
    const bool represented = status == P2225InventoryConversionStatus::Converted;
    bool ready = false;
    if (represented) {
        std::scoped_lock lock(mutex);
        const auto current = lookup();
        ready = current == selected && (!ticket || current.state->canSubmit(*ticket));
    }
    // Native sends can re-enter so do not call the native submitter while
    // holding the ingress lock. Conflicting snapshots/deltas invalidate the
    // baseline even when the earlier packet already went to the old client.
    const bool submitted = ready && submit(std::move(projected));
    if (ticket) {
        std::scoped_lock lock(mutex);
        const auto current = lookup();
        if (current == selected) current.state->finish(*ticket, full, submitted);
    }
    if (!represented) return Result::Unrepresentable;
    return submitted ? Result::Submitted : Result::Ignored;
}

} // namespace magicstar
