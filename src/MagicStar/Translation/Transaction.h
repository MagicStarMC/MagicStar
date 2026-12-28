#pragma once

#include "MagicStar/Translation/Inventory.h"

namespace magicstar::translation {

Delivery transaction(packet_adapters::ProtocolPair protocols, Frame frame, Exchange exchange);
Action interactionPrefix(packet_adapters::ProtocolPair protocols, std::string_view input, Exchange exchange,
                         std::size_t& consumed, std::string& output);

} // namespace magicstar::translation
