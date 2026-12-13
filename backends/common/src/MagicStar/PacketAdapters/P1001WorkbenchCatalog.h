#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "MagicStar/PacketAdapters/P1001CatalogItemToP2225.h"

namespace magicstar::packet_adapters {

struct P1001WorkbenchRecipe {
  std::uint32_t network_id = 0;
  std::int16_t ingredient_id = 0;
  std::int16_t ingredient_aux = 0;
  std::uint8_t ingredient_count = 0;
  P1001CatalogItemIdentity result;
  std::string result_user_data;
};

class P1001WorkbenchCatalog {
 public:
  explicit P1001WorkbenchCatalog(std::vector<P1001WorkbenchRecipe> recipes)
      : recipes_(std::move(recipes)) {
    std::ranges::sort(recipes_, {}, &P1001WorkbenchRecipe::network_id);
  }

  [[nodiscard]] const P1001WorkbenchRecipe* Find(std::uint32_t network_id) const {
    const auto row = std::ranges::lower_bound(recipes_, network_id, {}, &P1001WorkbenchRecipe::network_id);
    if (row == recipes_.end() || row->network_id != network_id || row->ingredient_id == 0 ||
        (row + 1 != recipes_.end() && (row + 1)->network_id == network_id)) return nullptr;
    return &*row;
  }

 private:
  std::vector<P1001WorkbenchRecipe> recipes_;
};

}  // namespace magicstar::packet_adapters
