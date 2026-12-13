#pragma once

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "MagicStar/PacketAdapters/FixtureEnvelope.h"
#include "MagicStar/PacketAdapters/P2225ItemRegistry.h"
#include "MagicStar/PacketAdapters/PacketWire.h"

namespace magicstar::packet_adapters {

struct P1001ToP2225RegistryPins {
  std::string_view native_client_sha256;
};

struct P1001PreparedItemRegistryToP2225;

class P1001ToP2225ItemBinding {
 public:
  P1001ToP2225ItemBinding(const P1001ToP2225ItemBinding&) = delete;
  P1001ToP2225ItemBinding& operator=(const P1001ToP2225ItemBinding&) = delete;

  [[nodiscard]] std::optional<std::int16_t> ToClientItemId(std::int32_t backend_id) const {
    if (backend_id == 0) return 0;
    const auto* item = FindBackendItem(backend_id);
    return item ? std::optional<std::int16_t>{item->client_id} : std::nullopt;
  }

  [[nodiscard]] std::optional<std::int16_t> ToBackendItemId(std::int32_t client_id) const {
    return Translate(client_ids_, client_id);
  }

  [[nodiscard]] bool MatchesBackendItemName(std::int16_t backend_id, std::string_view name) const {
    const auto bound_name = FindBackendItemName(backend_id);
    return bound_name && *bound_name == name;
  }

  [[nodiscard]] std::optional<std::string_view> FindBackendItemName(std::int32_t backend_id) const {
    const auto* item = FindBackendItem(backend_id);
    if (!item) return std::nullopt;
    return item->name;
  }

  [[nodiscard]] bool HasSharedItemName(std::string_view name) const {
    return FindBackendItemId(name).has_value();
  }

  [[nodiscard]] std::optional<std::int16_t> FindBackendItemId(std::string_view name) const {
    const auto match = std::ranges::lower_bound(names_, name, {}, &BackendItem::name);
    if (match == names_.end() || (*match)->name != name) return std::nullopt;
    return (*match)->id;
  }

 private:
  using IdPair = std::pair<std::int16_t, std::int16_t>;
  struct BackendItem {
    std::int16_t id;
    std::int16_t client_id;
    std::string name;
  };

  P1001ToP2225ItemBinding() = default;
  friend ItemRegistryStatus PrepareP1001ItemRegistryToP2225(
      std::string_view, std::string_view, P1001ToP2225RegistryPins, P1001PreparedItemRegistryToP2225&);

  static std::optional<std::int16_t> Translate(const std::vector<IdPair>& ids, std::int32_t id) {
    // Zero is the empty stack marker. The registry gives air its own nonzero ID.
    if (id == 0) return 0;
    const auto match = std::ranges::lower_bound(ids, id, {}, &IdPair::first);
    if (match == ids.end() || match->first != id) return std::nullopt;
    return match->second;
  }

  [[nodiscard]] const BackendItem* FindBackendItem(std::int32_t id) const {
    const auto match = std::ranges::lower_bound(backend_items_, id, {}, &BackendItem::id);
    return match != backend_items_.end() && match->id == id ? &*match : nullptr;
  }

  std::vector<BackendItem> backend_items_;
  std::vector<IdPair> client_ids_;
  std::vector<const BackendItem*> names_;
};

struct P1001PreparedItemRegistryToP2225 {
  std::string body;
  std::shared_ptr<const P1001ToP2225ItemBinding> binding;
};

// The source is the native server's outbound registry. Bind its unique IDs by
// name to the pinned client catalog, never to the order of a fixture.
[[nodiscard]] inline ItemRegistryStatus PrepareP1001ItemRegistryToP2225(
    std::string_view native_backend, std::string_view native_client,
    P1001ToP2225RegistryPins pins, P1001PreparedItemRegistryToP2225& output) {
  using Entry = detail::P2225ItemRegistryEntryView;
  using Status = ItemRegistryStatus;
  std::vector<Entry> backend;
  std::vector<Entry> client;
  auto status = detail::ReadP2225ItemRegistry(native_backend, backend);
  if (status != Status::Converted) return status;
  status = detail::ReadP2225ItemRegistry(native_client, client);
  if (status != Status::Converted) return status;
  if (backend.empty() || client.empty() ||
      !detail::validLowerHex(pins.native_client_sha256)) {
    return Status::Unsupported;
  }

  const auto digest = [](std::string_view bytes) {
    return sha256Hex(std::span(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()));
  };
  if (digest(native_client) != pins.native_client_sha256) return Status::Unsupported;

  const auto invalid_identity = [](const Entry& entry) {
    return !entry.name.starts_with("minecraft:") || entry.item_id == 0;
  };
  if (std::ranges::any_of(backend, invalid_identity)) return Status::Unsupported;

  std::ranges::sort(backend, {}, &Entry::name);
  std::ranges::sort(client, {}, &Entry::item_id);
  const auto max_matches = std::min(backend.size(), client.size());
  std::vector<std::string_view> rows;
  rows.reserve(max_matches);
  std::shared_ptr<P1001ToP2225ItemBinding> binding(new P1001ToP2225ItemBinding);
  binding->backend_items_.reserve(max_matches);
  binding->client_ids_.reserve(max_matches);
  for (const auto& target : client) {
    if (invalid_identity(target)) return Status::Unsupported;
    const auto source = std::ranges::lower_bound(backend, target.name, {}, &Entry::name);
    if (source == backend.end() || source->name != target.name) continue;
    rows.push_back(target.raw_entry);
    binding->backend_items_.push_back({source->item_id, target.item_id, std::string(source->name)});
    binding->client_ids_.emplace_back(target.item_id, source->item_id);
  }
  if (rows.empty()) return Status::Unsupported;
  std::ranges::sort(binding->backend_items_, {}, &P1001ToP2225ItemBinding::BackendItem::id);
  binding->names_.reserve(binding->backend_items_.size());
  for (const auto& item : binding->backend_items_) binding->names_.push_back(&item);
  std::ranges::sort(binding->names_, {}, &P1001ToP2225ItemBinding::BackendItem::name);

  // The selected raw rows and their count prefix fit within the validated
  // target body. Commit only after both indexes and the owned body are ready.
  std::string prepared;
  wire::appendVarUInt32(prepared, static_cast<std::uint32_t>(rows.size()));
  for (const auto row : rows) prepared.append(row);
  output = {std::move(prepared), std::move(binding)};
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters
