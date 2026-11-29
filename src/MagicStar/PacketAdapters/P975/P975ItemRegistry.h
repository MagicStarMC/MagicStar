#ifndef MAGICSTAR_PACKET_ADAPTERS_P975_ITEM_REGISTRY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P975_ITEM_REGISTRY_H_

#include "MagicStar/PacketAdapters/P975/P975ItemBinding.h"

namespace magicstar::packet_adapters {
namespace detail {
// The source remains 2225 regardless of the selected client's wire registry.
[[nodiscard]] inline P975ItemRegistryStatus ReadP975SourceItemRegistry(
    std::string_view body, std::vector<P2225ItemRegistryEntryView>& entries) {
  return ReadP2225ItemRegistry(body, entries);
}
}

[[nodiscard]] inline P975ItemRegistryStatus PrepareP975ItemRegistry(
    std::string_view body, P975RegistrySha256 sha256,
    P975PreparedItemRegistry& output) {
  if (body.size() > kP975ItemRegistryBodyBudget) return P975ItemRegistryStatus::TooLarge;
  const auto digest = sha256 ? sha256(body) : std::nullopt;
  if (!digest || *digest != detail::kP975ItemRegistrySourceSha256) {
    // The exact captured body already establishes every entry. Keep checking
    // entries individually for equivalent registries in a different order.
    std::vector<detail::P2225ItemRegistryEntryView> entries;
    const auto status = detail::ReadP975SourceItemRegistry(body, entries);
    if (status != P975ItemRegistryStatus::Converted) return status;
    const auto& facts = detail::kP975ItemRegistryFacts;
    if (!sha256 || entries.size() != facts.size())
      return P975ItemRegistryStatus::Unsupported;
    for (const auto& entry : entries) {
      auto fact = std::lower_bound(facts.begin(), facts.end(), entry.name,
          [](const auto& candidate, auto name) { return candidate.name < name; });
      if (fact == facts.end() || fact->name != entry.name ||
          fact->source_id != entry.item_id ||
          fact->component_based != entry.component_based ||
          fact->version != entry.version || fact->nbt_size != entry.raw_nbt.size())
        return P975ItemRegistryStatus::Unsupported;
      const auto componentDigest = sha256(entry.raw_nbt);
      if (!componentDigest || *componentDigest != fact->nbt_sha256)
        return P975ItemRegistryStatus::Unsupported;
    }
  }
  // Native 975 definitions and IDs are published together with their binding.
  // Both replacements are complete before mutation, including aliased input.
  const auto& native = detail::kP975ItemRegistryNativeBody;
  static_assert(native.size() <= kP975ItemRegistryBodyBudget);
  std::string converted(reinterpret_cast<const char*>(native.data()), native.size());
  static const std::shared_ptr<const P975ItemBinding> binding(new P975ItemBinding);
  output.body.swap(converted);
  output.binding = binding;
  return P975ItemRegistryStatus::Converted;
}
}
#endif
