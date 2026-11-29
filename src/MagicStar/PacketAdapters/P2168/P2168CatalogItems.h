#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_CATALOG_ITEMS_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_CATALOG_ITEMS_H_

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstdint>
#include <string_view>
#include <system_error>

#include "MagicStar/PacketAdapters/P2168/P2168Item.h"

namespace magicstar::packet_adapters {

enum class P2168CatalogReferenceStatus {
  Representable,
  KnownUnavailable,
  UnknownSource,
};

struct P2168RecipeNameResolution {
  P2168CatalogReferenceStatus status =
      P2168CatalogReferenceStatus::UnknownSource;
  std::string_view name;
};

namespace detail {

[[nodiscard]] inline P2168CatalogReferenceStatus ClassifyP2168CatalogItemId(
    std::int32_t item_id, const P2168ItemBinding& binding) {
  using Status = P2168CatalogReferenceStatus;
  if (binding.FindName(item_id)) return Status::Representable;
  auto found = std::find_if(
      kP2168ItemRegistryFacts.begin(), kP2168ItemRegistryFacts.end(),
      [item_id](const auto& fact) { return fact.source_id == item_id; });
  return found != kP2168ItemRegistryFacts.end() && found->target_id == 0
             ? Status::KnownUnavailable
             : Status::UnknownSource;
}

[[nodiscard]] inline P2168CatalogReferenceStatus ClassifyP2168CatalogItem(
    const P2225ItemView& item, const P2168ItemBinding& binding) {
  using Status = P2168CatalogReferenceStatus;
  // Only the Item envelope gives ID zero its empty-sentinel meaning. Plain
  // registry references in potion/container tuples still require advertisement.
  const auto item_status =
      item.item_id == 0 ? Status::Representable
                        : ClassifyP2168CatalogItemId(item.item_id, binding);
  const auto block_id = std::bit_cast<std::uint32_t>(item.block_network_id);
  auto block_status = Status::Representable;
  if (block_id != 0 && !ProjectP2225BlockNetworkIdToP2168(block_id)) {
    block_status = FindP2168BlockProjectionRow(block_id)
                       ? Status::KnownUnavailable
                       : Status::UnknownSource;
  }
  // Filtering a known new item must not conceal an unknown block reference.
  if (item_status == Status::UnknownSource ||
      block_status == Status::UnknownSource) {
    return Status::UnknownSource;
  }
  return item_status == Status::KnownUnavailable ||
                 block_status == Status::KnownUnavailable
             ? Status::KnownUnavailable
             : Status::Representable;
}

[[nodiscard]] inline P2168RecipeNameResolution ResolveP2168RecipeName(
    std::string_view name, std::int32_t metadata,
    const P2168ItemBinding& binding) {
  using Status = P2168CatalogReferenceStatus;
  const auto* fact = FindP2168CatalogItemFact(name);
  if (!fact) {
    const auto separator = name.rfind(':');
    if (separator == std::string_view::npos || metadata < 0 ||
        metadata == 32767) {
      return {};
    }
    auto suffix = name.substr(separator + 1);
    if (suffix.empty() || (suffix.size() > 1 && suffix.front() == '0') ||
        suffix.front() < '0' || suffix.front() > '9') {
      return {};
    }
    std::int32_t suffix_metadata = 0;
    auto parsed = std::from_chars(suffix.data(), suffix.data() + suffix.size(),
                                  suffix_metadata);
    if (parsed.ec != std::errc{} ||
        parsed.ptr != suffix.data() + suffix.size() ||
        suffix_metadata != metadata) {
      return {};
    }
    fact = FindP2168CatalogItemFact(name.substr(0, separator));
    if (!fact) return {};
  }
  // Full registered names take precedence over metadata-suffix interpretation.
  if (binding.ContainsName(fact->name)) {
    return {Status::Representable, fact->name};
  }
  return {
      fact->target_id == 0 ? Status::KnownUnavailable : Status::UnknownSource,
      fact->name};
}

}  // namespace detail
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_CATALOG_ITEMS_H_
