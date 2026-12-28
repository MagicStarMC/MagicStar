#pragma once

#include "MagicStar/Translation/Inventory.h"

namespace magicstar::packet_adapters { class P975RecipeCatalog; }

namespace magicstar::translation {

struct Directory {
    std::vector<std::uint32_t> networkIds;
    std::shared_ptr<const packet_adapters::P975RecipeCatalog> recipes;

    bool advertised(std::uint32_t id) const { return std::ranges::binary_search(networkIds, id); }
};

struct CatalogPublication {
    Delivery packet;
    std::shared_ptr<const Directory> directory{};
};

CatalogPublication catalogs(Route route, Frame packet, Exchange exchange, const Directory* previous);
Delivery unlocks(std::string_view body, const Directory* recipes);

} // namespace magicstar::translation
