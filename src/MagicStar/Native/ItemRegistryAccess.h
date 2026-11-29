#pragma once

#include "MagicStar/PacketAdapters/Common/ItemIdentity.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace magicstar::native {

std::optional<packet_adapters::ItemIdentity> ResolveNumericItem(
    std::int16_t itemId, std::uint32_t aux);

std::optional<packet_adapters::ItemIdentity> ResolveNamedItem(
    std::string_view name, std::uint32_t metadata);

} // namespace magicstar::native
