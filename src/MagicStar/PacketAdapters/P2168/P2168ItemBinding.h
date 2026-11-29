#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_ITEM_BINDING_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_ITEM_BINDING_H_

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "MagicStar/PacketAdapters/P2168/Data/P2168ItemRegistryData.h"
#include "MagicStar/PacketAdapters/P2225/P2225ItemRegistry.h"

namespace magicstar::packet_adapters {

namespace detail {

// Both pinned native Editor registries add this row to their ordinary tables.
inline constexpr P2168ItemRegistryFact kP2168EditorMapMarkerItem{
    "editor:map_marker_spawn_egg", 885, 880, false, 2, 3,
    "6630e884bb3a46b034db84b861a7ce6f3c3cd6d06e871bb2865e77d2af64ac9b"};

[[nodiscard]] inline const P2168ItemRegistryFact* FindP2168CatalogItemFact(
    std::string_view name) {
  if (name == kP2168EditorMapMarkerItem.name) return &kP2168EditorMapMarkerItem;
  auto found = std::lower_bound(
      kP2168ItemRegistryFacts.begin(), kP2168ItemRegistryFacts.end(), name,
      [](const auto& fact, std::string_view key) { return fact.name < key; });
  return found != kP2168ItemRegistryFacts.end() && found->name == name
             ? &*found
             : nullptr;
}

}  // namespace detail

using P2168RegistrySha256 = std::optional<std::string> (*)(std::string_view);
struct P2168PreparedItemRegistry;
[[nodiscard]] inline P2168ItemRegistryStatus PrepareP2168ItemRegistry(
    std::string_view body, P2168RegistrySha256 sha256,
    P2168PreparedItemRegistry& output);

class P2168ItemBinding {
 public:
  P2168ItemBinding(const P2168ItemBinding&) = delete;
  P2168ItemBinding& operator=(const P2168ItemBinding&) = delete;

  [[nodiscard]] std::optional<std::string_view> FindName(
      std::int32_t item_id) const {
    auto found = std::lower_bound(
        ids_.begin(), ids_.end(), item_id,
        [](auto fact, std::int32_t id) { return fact->source_id < id; });
    if (found == ids_.end() || (*found)->source_id != item_id)
      return std::nullopt;
    return (*found)->name;
  }

  [[nodiscard]] bool ContainsName(std::string_view name) const {
    auto found = std::lower_bound(
        names_.begin(), names_.end(), name,
        [](auto fact, std::string_view key) { return fact->name < key; });
    return found != names_.end() && (*found)->name == name;
  }
  [[nodiscard]] std::size_t size() const { return names_.size(); }

 private:
  friend P2168ItemRegistryStatus PrepareP2168ItemRegistry(
      std::string_view, P2168RegistrySha256, P2168PreparedItemRegistry&);

  explicit P2168ItemBinding(
      std::vector<const detail::P2168ItemRegistryFact*> advertised)
      : names_(std::move(advertised)), ids_(names_) {
    std::sort(names_.begin(), names_.end(), [](auto left, auto right) {
      return left->name < right->name;
    });
    std::sort(ids_.begin(), ids_.end(), [](auto left, auto right) {
      return left->source_id < right->source_id;
    });
  }

  std::vector<const detail::P2168ItemRegistryFact*> names_;
  std::vector<const detail::P2168ItemRegistryFact*> ids_;
};

struct P2168PreparedItemRegistry {
  std::string body;
  std::shared_ptr<const P2168ItemBinding> binding;
};

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_ITEM_BINDING_H_
