#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225StartGameReader.h"
#include "MagicStar/Translation/Route.h"

#include <map>
#include <memory>
#include <vector>

namespace magicstar::translation {

class ItemTable;

struct Definitions {
    std::vector<packet_adapters::detail::StartGameBlockDefinition> blocks;
    struct Components {
        std::string name;
        std::string network_nbt;
    };
    std::map<int, std::vector<Components>> items;
};

struct AnnouncedPlayer {
    std::uint64_t runtime{};
    std::int64_t unique{-1};
};

[[nodiscard]] std::shared_ptr<const Definitions> readDefinitions(std::string_view blocks,
                                                                 std::string_view components = {});
[[nodiscard]] std::string legacyComponents(const Definitions& definitions, const ItemTable& items);
[[nodiscard]] Delivery startGame(Route route, std::string_view body, std::string_view embedded,
                                 const std::shared_ptr<const Definitions>& definitions,
                                 AnnouncedPlayer& player);

} // namespace magicstar::translation
