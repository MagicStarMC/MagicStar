#ifndef MAGICSTAR_PACKET_ADAPTERS_P2193_ITEM_REGISTRY_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2193_ITEM_REGISTRY_H_

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "MagicStar/PacketAdapters/P2193/Data/P2193ItemRegistryData.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P2225/P2225ItemRegistry.h"

namespace magicstar::packet_adapters {

using P2193ItemRegistryStatus = ItemRegistryStatus;
using P2193RegistrySha256 = std::optional<std::string> (*)(std::string_view);
struct P2193PreparedItemRegistry;

class P2193ItemBinding {
 public:
  P2193ItemBinding(const P2193ItemBinding&) = delete;
  P2193ItemBinding& operator=(const P2193ItemBinding&) = delete;

  // Zero is the empty-stack sentinel on both wires. Air is a registered item
  // (-158); holes and source-only items have no translation.
  [[nodiscard]] static std::optional<std::int16_t> ToTargetItemId(std::int32_t id) {
    return Translate<&Run::first_source, &Run::first_target>(id);
  }

  [[nodiscard]] std::optional<std::int16_t> ToSourceItemId(std::int32_t id) const {
    return Translate<&Run::first_target, &Run::first_source>(id);
  }

  [[nodiscard]] bool ContainsName(std::string_view name) const {
    return std::ranges::binary_search(item_names_, name, {}, [](const std::string& item) {
      return std::string_view(item);
    });
  }

  [[nodiscard]] std::size_t size() const { return detail::kP2193ItemOrder.size(); }

 private:
  using Run = detail::P2193ItemIdRun;
  friend ItemRegistryStatus PrepareP2193ItemRegistry(
      std::string_view, P2193RegistrySha256, P2193PreparedItemRegistry&);
  P2193ItemBinding() = default;
  std::vector<std::string> item_names_;

  template <auto From, auto To>
  static std::optional<std::int16_t> Translate(std::int32_t id) {
    if (id == 0) return 0;
    const auto& runs = detail::kP2193ItemIdRuns;
    auto run = std::ranges::upper_bound(runs, id, {}, From);
    if (run == runs.begin()) return std::nullopt;
    --run;
    const auto first = (*run).*From;
    if (id >= first + run->length) return std::nullopt;
    return static_cast<std::int16_t>((*run).*To + (id - first));
  }
};

struct P2193PreparedItemRegistry {
  std::string body;
  std::shared_ptr<const P2193ItemBinding> binding;
};

[[nodiscard]] inline ItemRegistryStatus PrepareP2193ItemRegistry(
    std::string_view body, P2193RegistrySha256 sha256,
    P2193PreparedItemRegistry& output) {
  using Entry = detail::P2225ItemRegistryEntryView;
  std::vector<Entry> entries;
  auto status = detail::ReadP2225ItemRegistry(body, entries);
  if (status != ItemRegistryStatus::Converted) return status;
  if (!sha256 || entries.size() != detail::kP2193SourceItemCount)
    return ItemRegistryStatus::Unsupported;
  const auto matches = [sha256](std::string_view bytes, std::string_view expected) {
    try {
      auto digest = sha256(bytes);
      return digest && *digest == expected;
    } catch (...) {
      return false;
    }
  };

  // BDS can enumerate its registry in a different order on each run.
  // Hash the count and every original row, including the four newer items.
  std::ranges::sort(entries, {}, &Entry::item_id);
  std::string converted;
  converted.reserve(body.size());
  wire::appendVarUInt32(converted, detail::kP2193SourceItemCount);
  for (const auto& entry : entries) converted.append(entry.raw_entry);
  if (!matches(converted, detail::kP2193CanonicalSourceItemsSha256))
    return ItemRegistryStatus::Unsupported;

  std::shared_ptr<P2193ItemBinding> binding(new P2193ItemBinding);
  binding->item_names_.reserve(binding->size());
  converted.clear();
  wire::appendVarUInt32(converted, static_cast<std::uint32_t>(binding->size()));
  for (const auto source_id : detail::kP2193ItemOrder) {
    auto entry = std::ranges::lower_bound(entries, source_id, {}, &Entry::item_id);
    auto target_id = binding->ToTargetItemId(source_id);
    if (entry == entries.end() || entry->item_id != source_id || !target_id)
      return ItemRegistryStatus::Unsupported;
    binding->item_names_.emplace_back(entry->name);
    // The signed LE16 ID immediately follows the validated wire name.
    const auto name_end = entry->name.data() + entry->name.size();
    const auto id_offset = converted.size() + (name_end - entry->raw_entry.data());
    const auto bits = static_cast<std::uint16_t>(*target_id);
    converted.append(entry->raw_entry);
    converted[id_offset] = static_cast<char>(bits & 0xffU);
    converted[id_offset + 1] = static_cast<char>(bits >> 8);
  }
  if (!matches(converted, detail::kP2193TargetItemsSha256))
    return ItemRegistryStatus::Unsupported;
  std::ranges::sort(binding->item_names_);

  // Both replacements are ready before any write; body may alias output.body.
  output.body.swap(converted);
  output.binding = std::move(binding);
  return ItemRegistryStatus::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2193_ITEM_REGISTRY_H_
