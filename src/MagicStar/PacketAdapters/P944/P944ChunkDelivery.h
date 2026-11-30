#ifndef MAGICSTAR_PACKET_ADAPTERS_P944_CHUNKS_H_
#define MAGICSTAR_PACKET_ADAPTERS_P944_CHUNKS_H_

#include <array>

#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockUpdates.h"
#include "MagicStar/PacketAdapters/P944/P944Registry.h"

namespace magicstar::packet_adapters {
namespace detail {

// 944 and 1001 share this uncached output envelope. Their registries are
// different, so every palette/update lookup belongs to the 944 target.
struct P944ChunkTarget : P1001ChunkTarget {
  static std::optional<std::uint32_t> Project(std::uint32_t source_id) {
    return ProjectP2225TerrainToP944(source_id);
  }
  static bool HasSource(std::uint32_t source_id) {
    return FindBlockProjectionRow(kP944BlockProjectionRows, source_id) != nullptr;
  }
};

struct P924ChunkTarget : P944ChunkTarget {
  static std::optional<std::uint32_t> Project(std::uint32_t source_id) {
    return ProjectP2225TerrainToP924(source_id);
  }
  static void AppendBlockY(std::string& output, std::int32_t y) { AppendP924BlockY(output, y); }
};

struct SingleHeightMapChunkTarget : P924ChunkTarget {
  static bool WriteEntry(const P2225SubChunkEntryView& view, std::string_view payload, std::string& output) {
    if (!AppendChunkBytes(output, view.offsets)) return false;
    output.push_back(static_cast<char>(view.result));
    wire::appendVarUInt32(output, static_cast<std::uint32_t>(payload.size()));
    if (!AppendChunkBytes(output, payload)) return false;
    const auto& map = view.maps.front();
    // Type 4 has no meaning in the single-map format. An absent map is valid.
    output.push_back(static_cast<char>(map.type == 4 ? 0 : map.type));
    if (map.rows)
      for (auto row : *map.rows)
        if (!AppendChunkBytes(output, row)) return false;
    return output.size() <= kP2225ChunkBodyBudget;
  }
};

inline auto LegacyTerrainProjector(int protocol) {
  const auto* delta = protocol <= 827 ? FindP121RegistryDelta(protocol) : nullptr;
  return [delta](std::uint32_t id) {
    return delta ? ProjectP2225TerrainToP121(id, *delta) : ProjectP2225TerrainToP924(id);
  };
}

}  // namespace detail

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP924(
    std::string_view body, std::string& output) {
  return detail::ConvertLevelChunk<detail::P924ChunkTarget>(body, output);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP924(
    std::string_view body, std::string& output) {
  return detail::ConvertSubChunk<detail::P924ChunkTarget>(body, output, nullptr, nullptr);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP924(
    std::uint32_t packet_id, std::string_view body, std::string& output) {
  return detail::ConvertBlockUpdate<detail::P924ChunkTarget>(packet_id, body, output);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP121(
    int protocol, std::uint32_t packet_id, std::string_view body, std::string& output) {
  if (!P121ReadinessBit(protocol)) return P2225ChunkConversionStatus::Unsupported;
  if (protocol <= 844)
    return detail::ConvertBlockUpdate<detail::P924ChunkTarget, detail::SignedSubChunkUpdateCenter>(
        packet_id, body, output, detail::LegacyTerrainProjector(protocol));
  return ConvertP2225BlockUpdateToP924(packet_id, body, output);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP121(
    int protocol, std::string_view body, std::string& output) {
  if (!P121ReadinessBit(protocol)) return P2225ChunkConversionStatus::Unsupported;
  return detail::ConvertLevelChunk<detail::P924ChunkTarget>(body, output, detail::LegacyTerrainProjector(protocol));
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP121(
    int protocol, std::string_view body, std::string& output) {
  if (!P121ReadinessBit(protocol)) return P2225ChunkConversionStatus::Unsupported;
  const auto project = detail::LegacyTerrainProjector(protocol);
  if (protocol < 818)
    return detail::ConvertSubChunk<detail::SingleHeightMapChunkTarget>(body, output, nullptr, nullptr, project);
  return detail::ConvertSubChunk<detail::P924ChunkTarget>(body, output, nullptr, nullptr, project);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP944(
    std::string_view body, std::string& output) {
  return detail::ConvertLevelChunk<detail::P944ChunkTarget>(body, output);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP944(
    std::string_view body, std::string& output,
    std::uint32_t* reasons = nullptr, P2225ChunkDiagnostics* diagnostics = nullptr) {
  return detail::ConvertSubChunk<detail::P944ChunkTarget>(body, output, reasons, diagnostics);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP944(
    std::uint32_t packet_id, std::string_view body, std::string& output) {
  return detail::ConvertBlockUpdate<detail::P944ChunkTarget>(packet_id, body, output);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP944SubChunkRequestToP2225(
    std::string_view frame, std::string& output) {
  using Status = P2225ChunkConversionStatus;
  if (frame.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
  detail::ChunkCursor cursor(frame);
  const auto header = cursor.Var32();
  if (!cursor.Valid() || header != 175) return Status::Malformed;
  const auto dimension = cursor.Signed32();
  std::array<std::int32_t, 3> center{};
  for (auto& coordinate : center) coordinate = cursor.Signed32();
  const auto count_bytes = cursor.Take(4);
  if (!cursor.Valid()) return Status::Malformed;
  const auto count = wire::little32(count_bytes);
  if (count > cursor.Remaining() / 3) return Status::Malformed;
  const auto offsets = cursor.Take(static_cast<std::size_t>(count) * 3);
  if (!cursor.Finished()) return Status::Malformed;
  std::string converted;
  wire::appendVarUInt32(converted, header);
  detail::AppendChunkSigned(converted, dimension);
  wire::appendVarUInt32(converted, count);
  converted.append(offsets);
  for (auto coordinate : center)
    detail::AppendChunkFixed32(converted, std::bit_cast<std::uint32_t>(coordinate));
  if (converted.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P944_CHUNKS_H_
