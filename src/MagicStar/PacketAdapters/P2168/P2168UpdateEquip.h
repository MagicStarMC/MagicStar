#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_UPDATE_EQUIP_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_UPDATE_EQUIP_H_

#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225UpdateEquipReader.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ValidateP2168UpdateEquip(std::string_view body) {
  return detail::ReadP2225MountEquipLayout(body) != detail::P2225MountEquipLayout::Invalid;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_UPDATE_EQUIP_H_
