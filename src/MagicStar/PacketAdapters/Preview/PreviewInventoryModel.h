#pragma once

#include "MagicStar/PacketAdapters/Preview/PreviewWireModel.h"

#include <cstdint>

namespace magicstar::packet_adapters::preview_inventory {

// 2225 and 2259 share all four disc press slots. Older releases stop before them.
inline constexpr std::uint8_t kLastLegacyContainer = 66;
inline constexpr std::uint8_t kFirstChangedContainer = kLastLegacyContainer + 1;
inline constexpr std::uint8_t kLastSharedContainer = 70;
inline constexpr std::uint8_t kLastPreviewContainer = 71;

[[nodiscard]] constexpr std::uint8_t LastSourceContainer(preview_wire::WireModel model) {
    return model == preview_wire::WireModel::P2225 ? kLastSharedContainer : kLastPreviewContainer;
}

} // namespace magicstar::packet_adapters::preview_inventory
