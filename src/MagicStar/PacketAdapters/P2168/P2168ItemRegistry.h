#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_ITEM_REGISTRY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_ITEM_REGISTRY_H_

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P2168/P2168ItemBinding.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline P2168ItemRegistryStatus PrepareP2168ItemRegistry(
    std::string_view body, P2168RegistrySha256 sha256,
    P2168PreparedItemRegistry& output) {
  std::vector<detail::P2225ItemRegistryEntryView> entries;
  auto status = detail::ReadP2225ItemRegistry(body, entries);
  if (status != P2168ItemRegistryStatus::Converted) return status;
  const auto ordinary_count = detail::kP2168ItemRegistryFacts.size();
  const bool editor_profile = entries.size() == ordinary_count + 1;
  if (!sha256 || (entries.size() != ordinary_count && !editor_profile))
    return P2168ItemRegistryStatus::Unsupported;
  const auto advertised_count =
      detail::kP2168ItemRegistryAdvertisableCount + (editor_profile ? 1 : 0);
  std::string converted;
  wire::appendVarUInt32(converted, static_cast<std::uint32_t>(advertised_count));
  std::vector<const detail::P2168ItemRegistryFact*> advertised;
  advertised.reserve(advertised_count);
  // The parser guarantees unique names and IDs. The profile count and exact
  // facts require every ordinary row and permit the Editor row only as an extra.
  for (const auto& entry : entries) {
    const auto* fact = detail::FindP2168CatalogItemFact(entry.name);
    if (!fact || (!editor_profile && fact == &detail::kP2168EditorMapMarkerItem) ||
        fact->source_id != entry.item_id ||
        fact->component_based != entry.component_based ||
        fact->version != entry.version ||
        fact->nbt_size != entry.raw_nbt.size())
      return P2168ItemRegistryStatus::Unsupported;
    auto digest = sha256(entry.raw_nbt);
    if (!digest || *digest != fact->nbt_sha256)
      return P2168ItemRegistryStatus::Unsupported;
    if (fact->target_id == 0) continue;
    if (entry.raw_entry.size() >
        kP2168ItemRegistryBodyBudget - converted.size())
      return P2168ItemRegistryStatus::TooLarge;
    converted.append(entry.raw_entry);
    advertised.push_back(fact);
  }
  // Build both replacements before publishing: body may alias output.body.
  std::shared_ptr<const P2168ItemBinding> binding(
      new P2168ItemBinding(std::move(advertised)));
  output.body.swap(converted);
  output.binding.swap(binding);
  return P2168ItemRegistryStatus::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_ITEM_REGISTRY_H_
