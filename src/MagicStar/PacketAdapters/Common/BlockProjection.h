#ifndef MAGICSTAR_PACKETADAPTERS_BLOCK_PROJECTION_H_
#define MAGICSTAR_PACKETADAPTERS_BLOCK_PROJECTION_H_

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>

namespace magicstar::packet_adapters {

// Rows must be sorted by assigned source ID, independently of their raw hashes.
template <typename Rows>
[[nodiscard]] const typename Rows::value_type* FindBlockProjectionRow(
    const Rows& rows, std::uint32_t source_id) {
  auto found = std::lower_bound(
      rows.begin(), rows.end(), source_id,
      [](const auto& row, std::uint32_t id) { return row.source < id; });
  return found != rows.end() && found->source == source_id ? &*found : nullptr;
}

// Missing targets include the generated uint64 sentinel above the uint32 range.
template <typename Rows>
[[nodiscard]] std::optional<std::uint32_t> ProjectBlockNetworkId(
    const Rows& rows, std::uint32_t source_id) {
  auto row = FindBlockProjectionRow(rows, source_id);
  if (!row || row->target > std::numeric_limits<std::uint32_t>::max()) {
    return std::nullopt;
  }
  return static_cast<std::uint32_t>(row->target);
}

// Display aliases are deliberately separate from strict item representability.
template <typename Rows, typename Aliases>
[[nodiscard]] std::optional<std::uint32_t> ProjectTerrainBlock(
    const Rows& rows, const Aliases& aliases, std::uint32_t source_id) {
  if (auto target = ProjectBlockNetworkId(rows, source_id)) {
    return target;
  }
  auto alias = FindBlockProjectionRow(aliases, source_id);
  if (!alias || alias->target > std::numeric_limits<std::uint32_t>::max()) {
    return std::nullopt;
  }
  return static_cast<std::uint32_t>(alias->target);
}

template <auto ProjectDisplay, auto ProjectExact>
[[nodiscard]] std::optional<std::uint32_t> ResolveInteractionBlockNetworkId(
    std::uint32_t advertised, std::optional<std::uint32_t> loaded) {
  if (loaded && ProjectDisplay(*loaded) == advertised) return loaded;
  // Only the loaded world identifies a display alias. An unchanged exact
  // state can still reach the native handler if the loaded state has changed.
  if (ProjectExact(advertised) == advertised) return advertised;
  return std::nullopt;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKETADAPTERS_BLOCK_PROJECTION_H_
