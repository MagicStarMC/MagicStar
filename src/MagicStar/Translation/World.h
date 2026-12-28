#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225StartGameReader.h"
#include "MagicStar/Translation/Route.h"

#include <memory>

namespace magicstar::translation {

using Definitions = std::vector<packet_adapters::detail::StartGameBlockDefinition>;

struct AnnouncedPlayer {
    std::uint64_t runtime{};
    std::int64_t unique{-1};
};

[[nodiscard]] std::shared_ptr<const Definitions> readDefinitions(std::string_view encoded);
[[nodiscard]] Delivery startGame(Route route, std::string_view body, std::string_view embedded,
                                 const std::shared_ptr<const Definitions>& definitions,
                                 AnnouncedPlayer& player);

} // namespace magicstar::translation
