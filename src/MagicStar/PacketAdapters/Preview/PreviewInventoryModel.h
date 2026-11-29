#pragma once

#include "MagicStar/PacketAdapters/Preview/PreviewWireModel.h"

#include <cstdint>

namespace magicstar::packet_adapters::preview_inventory {

inline constexpr std::uint8_t kLastSharedContainer = 66;
inline constexpr std::uint8_t kFirstChangedContainer = kLastSharedContainer + 1;
inline constexpr std::uint8_t kLastPreviewContainer = 71;

[[nodiscard]] constexpr std::uint8_t LastSourceContainer(preview_wire::WireModel model) {
    return model == preview_wire::WireModel::P2225 ? 70 : kLastPreviewContainer;
}

} // namespace magicstar::packet_adapters::preview_inventory
