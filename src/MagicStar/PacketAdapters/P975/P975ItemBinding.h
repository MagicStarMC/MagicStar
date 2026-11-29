#ifndef MAGICSTAR_PACKET_ADAPTERS_P975_ITEM_BINDING_H_
#define MAGICSTAR_PACKET_ADAPTERS_P975_ITEM_BINDING_H_

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "MagicStar/PacketAdapters/P975/Data/P975ItemRegistryData.h"
#include "MagicStar/PacketAdapters/P2225/P2225ItemRegistry.h"

namespace magicstar::packet_adapters {
using P975ItemRegistryStatus = P2168ItemRegistryStatus;
using P975RegistrySha256 = std::optional<std::string> (*)(std::string_view);
inline constexpr std::size_t kP975ItemRegistryBodyBudget = kP2168ItemRegistryBodyBudget;
struct P975PreparedItemRegistry;
[[nodiscard]] inline P975ItemRegistryStatus PrepareP975ItemRegistry(
    std::string_view, P975RegistrySha256, P975PreparedItemRegistry&);

class P975ItemBinding {
 public:
  P975ItemBinding(const P975ItemBinding&) = delete;
  P975ItemBinding& operator=(const P975ItemBinding&) = delete;
  [[nodiscard]] std::optional<std::int16_t> TargetId(std::int32_t id) const {
    const auto* fact = FindSource(id);
    return fact ? std::optional<std::int16_t>{fact->target_id} : std::nullopt;
  }
  [[nodiscard]] std::optional<std::int16_t> SourceId(std::int32_t id) const {
    const auto* fact = FindTarget(id);
    return fact ? std::optional<std::int16_t>{fact->source_id} : std::nullopt;
  }
  [[nodiscard]] std::optional<std::string_view> FindName(std::int32_t id) const {
    const auto* fact = FindSource(id);
    return fact ? std::optional<std::string_view>{fact->name} : std::nullopt;
  }
  [[nodiscard]] std::optional<std::string_view> FindTargetName(std::int32_t id) const {
    const auto* fact = FindTarget(id);
    return fact ? std::optional<std::string_view>{fact->name} : std::nullopt;
  }
  [[nodiscard]] bool ContainsName(std::string_view name) const {
    auto found = std::lower_bound(names_.begin(), names_.end(), name,
        [](auto fact, auto key) { return fact->name < key; });
    return found != names_.end() && (*found)->name == name;
  }
  [[nodiscard]] std::size_t size() const { return names_.size(); }

 private:
  using Fact = detail::P975ItemRegistryFact;
  friend P975ItemRegistryStatus PrepareP975ItemRegistry(
      std::string_view, P975RegistrySha256, P975PreparedItemRegistry&);
  P975ItemBinding() {
    names_.reserve(detail::kP975ItemRegistryAdvertisableCount);
    for (const auto& fact : detail::kP975ItemRegistryFacts)
      if (fact.target_id != 0) names_.push_back(&fact);
    sources_ = targets_ = names_;
    std::sort(sources_.begin(), sources_.end(), [](auto a, auto b) { return a->source_id < b->source_id; });
    std::sort(targets_.begin(), targets_.end(), [](auto a, auto b) { return a->target_id < b->target_id; });
  }
  [[nodiscard]] const Fact* FindSource(std::int32_t id) const {
    auto found = std::lower_bound(sources_.begin(), sources_.end(), id,
        [](auto fact, auto key) { return fact->source_id < key; });
    return found != sources_.end() && (*found)->source_id == id ? *found : nullptr;
  }
  [[nodiscard]] const Fact* FindTarget(std::int32_t id) const {
    auto found = std::lower_bound(targets_.begin(), targets_.end(), id,
        [](auto fact, auto key) { return fact->target_id < key; });
    return found != targets_.end() && (*found)->target_id == id ? *found : nullptr;
  }
  std::vector<const Fact*> names_;
  std::vector<const Fact*> sources_;
  std::vector<const Fact*> targets_;
};

struct P975PreparedItemRegistry {
  std::string body;
  std::shared_ptr<const P975ItemBinding> binding;
};
}
#endif
