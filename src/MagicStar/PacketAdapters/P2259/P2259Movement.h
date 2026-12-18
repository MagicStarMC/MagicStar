#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/Preview/PreviewBackendProjection.h"
#include "MagicStar/PacketAdapters/Preview/PreviewPlayerMovement.h"

namespace magicstar::packet_adapters::p2259 {

struct SwapOffhandObservation {
    bool removed{};
    bool itemInteraction{};
    bool stackRequest{};
};

[[nodiscard]] inline bool ProjectMovement(std::string_view body, std::string& output,
                                          SwapOffhandObservation* observation = nullptr) {
    if (observation) *observation = {};
    constexpr AdapterKey input{PacketDirection::ClientToServer, {2259, 2225}, 144};
    const auto projection = preview_backend::ProjectPacket(input, body, output);
    if (projection) return true;
    if (!projection.body || projection.body->disposition != preview_wire::BodyDisposition::CannotRepresent)
        return false;

    // The shared reader already checked the eight floats, unique flags and canonical VarInts.
    // Only locate the two controls here. All other fields stay in their original wire order.
    constexpr std::size_t countOffset = 8 * sizeof(float);
    auto offset = countOffset;
    const auto count = wire::readVarUInt<std::uint32_t>(body, offset);
    if (!count) return false;
    std::size_t swapBegin = std::string_view::npos;
    std::size_t swapEnd = 0;
    SwapOffhandObservation controls;
    for (std::uint32_t i = 0; i < *count; ++i) {
        const auto start = offset;
        const auto flag = wire::readVarUInt<std::uint32_t>(body, offset);
        if (!flag) return false;
        if (*flag == (preview_ingress::kChangedInputFlag << 1)) {
            controls.removed = true;
            swapBegin = start;
            swapEnd = offset;
        }
        if (*flag == (preview_ingress::implementation::kItemInteraction << 1)) controls.itemInteraction = true;
        if (*flag == (preview_ingress::implementation::kItemStackRequest << 1)) controls.stackRequest = true;
    }
    const auto modeOffset = offset;
    const auto mode = wire::readVarUInt<std::uint32_t>(body, offset);
    if (!mode) return false;
    const bool mixed = *mode == preview_ingress::implementation::kGamePadAndMouse;
    if (!mixed && swapBegin == std::string_view::npos) return false;

    std::string adjusted;
    adjusted.reserve(body.size());
    adjusted.append(body.substr(0, offset));
    if (mixed) adjusted[modeOffset] = '\3'; // GamePad
    if (swapBegin != std::string_view::npos) {
        // Forwarding SwapOffhand as 2225 InternalUpdate would synthesize a server-only flag.
        --adjusted[countOffset];
        adjusted.erase(swapBegin, swapEnd - swapBegin);
    }
    adjusted.append(body.substr(offset));
    // The first projection can reject a flag before validating the embedded request or tail.
    if (!preview_backend::ProjectPacket(input, adjusted, output)) return false;
    if (observation && controls.removed) *observation = controls;
    return true;
}

} // namespace magicstar::packet_adapters::p2259
