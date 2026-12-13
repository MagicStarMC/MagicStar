#ifndef MAGICSTAR_PACKETADAPTERS_BLOCK_PROJECTION_H_
#define MAGICSTAR_PACKETADAPTERS_BLOCK_PROJECTION_H_

#include <algorithm>
#include <array>
#include <cstddef>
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

// A palette lookup only needs the rows with the same 12 high ID bits.
// The 23,960-row registries currently have at most 16 rows per bucket.
// Build the boundaries at compile time; small alias tables keep binary search.
template <typename Row, std::size_t N>
struct BlockProjectionIndex {
  static_assert(N <= std::numeric_limits<std::uint16_t>::max());
  static constexpr unsigned kShift = 20;
  const std::array<Row, N>& rows;
  std::array<std::uint16_t, (1U << (32 - kShift)) + 1> offsets{};

  constexpr explicit BlockProjectionIndex(const std::array<Row, N>& sorted) : rows(sorted) {
    auto* starts = offsets.data();
    for (const auto& row : sorted) ++starts[(row.source >> kShift) + 1];
    for (std::size_t i = 1; i < offsets.size(); ++i) starts[i] += starts[i - 1];
  }
};

template <typename Row, std::size_t N>
[[nodiscard]] const Row* FindBlockProjectionRow(
    const BlockProjectionIndex<Row, N>& index, std::uint32_t source_id) {
  const auto bucket = source_id >> index.kShift;
  const auto end = index.offsets[bucket + 1];
  for (auto i = index.offsets[bucket]; i < end; ++i) {
    if (index.rows[i].source == source_id) return &index.rows[i];
  }
  return nullptr;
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
