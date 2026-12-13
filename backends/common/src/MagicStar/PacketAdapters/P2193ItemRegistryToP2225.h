#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "MagicStar/PacketAdapters/P2193ItemRegistryData.h"
#include "MagicStar/PacketAdapters/P2193ItemRegistryToP2225Data.h"
#include "MagicStar/PacketAdapters/P2225ItemRegistry.h"
#include "MagicStar/PacketAdapters/PacketWire.h"

namespace magicstar::packet_adapters {

using P2193ToP2225RegistrySha256 = std::optional<std::string> (*)(std::string_view);
struct P2193PreparedItemRegistryToP2225;

class P2193ToP2225ItemBinding {
 public:
  P2193ToP2225ItemBinding(const P2193ToP2225ItemBinding&) = delete;
  P2193ToP2225ItemBinding& operator=(const P2193ToP2225ItemBinding&) = delete;

  [[nodiscard]] std::optional<std::int16_t> ToClientItemId(std::int32_t backend_id) const {
    return Translate<&Run::first_target, &Run::first_source>(backend_id);
  }

  [[nodiscard]] std::optional<std::int16_t> ToBackendItemId(std::int32_t client_id) const {
    return Translate<&Run::first_source, &Run::first_target>(client_id);
  }

  [[nodiscard]] std::optional<std::int16_t> FindBackendItemId(std::string_view name) const {
    const auto item = std::ranges::lower_bound(backend_items_by_name_, name, {}, &NamedItem::first);
    if (item == backend_items_by_name_.end() || item->first != name) return std::nullopt;
    return item->second;
  }

 private:
  // The native registry for the existing mapping is 2225 (first_source).
  using Run = detail::P2193ItemIdRun;
  using NamedItem = std::pair<std::string, std::int16_t>;
  friend ItemRegistryStatus PrepareP2193ItemRegistryToP2225(
      std::string_view, P2193ToP2225RegistrySha256, P2193PreparedItemRegistryToP2225&);
  P2193ToP2225ItemBinding() = default;

  template <auto From, auto To>
  static std::optional<std::int16_t> Translate(std::int32_t id) {
    // Empty stacks use zero, while air is a registered item.
    if (id == 0) return 0;
    const auto& runs = detail::kP2193ItemIdRuns;
    auto run = std::ranges::upper_bound(runs, id, {}, From);
    if (run == runs.begin()) return std::nullopt;
    --run;
    const auto first = (*run).*From;
    if (id >= first + run->length) return std::nullopt;
    return static_cast<std::int16_t>((*run).*To + (id - first));
  }

  std::vector<NamedItem> backend_items_by_name_;
};

struct P2193PreparedItemRegistryToP2225 {
  std::string body;
  std::shared_ptr<const P2193ToP2225ItemBinding> binding;
};

[[nodiscard]] inline ItemRegistryStatus PrepareP2193ItemRegistryToP2225(
    std::string_view body, P2193ToP2225RegistrySha256 sha256,
    P2193PreparedItemRegistryToP2225& output) {
  using Entry = detail::P2225ItemRegistryEntryView;
  std::vector<Entry> entries;
  const auto status = detail::ReadP2225ItemRegistry(body, entries);
  if (status != ItemRegistryStatus::Converted) return status;
  if (!sha256 || entries.size() != detail::kP2193ToP2225ItemCount)
    return ItemRegistryStatus::Unsupported;
  const auto matches = [sha256](std::string_view bytes, std::string_view expected) {
    try {
      const auto digest = sha256(bytes);
      return digest && *digest == expected;
    } catch (...) {
      return false;
    }
  };

  // BDS row order can vary. The shared runs preserve order by signed ID.
  std::ranges::sort(entries, {}, &Entry::item_id);
  std::string converted;
  converted.reserve(body.size());
  wire::appendVarUInt32(converted, static_cast<std::uint32_t>(entries.size()));
  auto row_offset = converted.size();
  for (const auto& entry : entries) converted.append(entry.raw_entry);
  if (!matches(converted, detail::kP2193CanonicalBackendItemsSha256))
    return ItemRegistryStatus::Unsupported;

  std::shared_ptr<P2193ToP2225ItemBinding> binding(new P2193ToP2225ItemBinding);
  for (const auto& entry : entries) {
    const auto client_id = binding->ToClientItemId(entry.item_id);
    if (entry.item_id == 0 || !client_id) return ItemRegistryStatus::Unsupported;
    const auto name_end = entry.name.data() + entry.name.size();
    const auto id_offset = row_offset + static_cast<std::size_t>(name_end - entry.raw_entry.data());
    const auto bits = static_cast<std::uint16_t>(*client_id);
    converted[id_offset] = static_cast<char>(bits & 0xffU);
    converted[id_offset + 1] = static_cast<char>(bits >> 8);
    row_offset += entry.raw_entry.size();
  }
  if (!matches(converted, detail::kP2225CanonicalCommonItemsSha256))
    return ItemRegistryStatus::Unsupported;

  auto& backend_items = binding->backend_items_by_name_;
  backend_items.reserve(entries.size());
  for (const auto& entry : entries) backend_items.emplace_back(entry.name, entry.item_id);
  std::ranges::sort(backend_items, {}, &P2193ToP2225ItemBinding::NamedItem::first);

  output.body.swap(converted);
  output.binding = std::move(binding);
  return ItemRegistryStatus::Converted;
}

}  // namespace magicstar::packet_adapters
