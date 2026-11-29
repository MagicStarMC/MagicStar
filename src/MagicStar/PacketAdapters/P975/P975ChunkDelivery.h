#ifndef MAGICSTAR_PACKETADAPTERS_P975_CHUNK_DELIVERY_H_
#define MAGICSTAR_PACKETADAPTERS_P975_CHUNK_DELIVERY_H_

#include "MagicStar/PacketAdapters/P2225/P2225ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P975/P975BlockProjection.h"

namespace magicstar::packet_adapters {
namespace detail {
// The 975 wire envelope matches 1001. Its block candidates are independently
// pinned: in particular potent sulfur and sulfur spike differ from 1001.
struct P975ChunkTarget : P1001ChunkTarget {
  static std::optional<std::uint32_t> Project(std::uint32_t source_id) {
    return ProjectP2225TerrainBlockToP975(source_id);
  }
  static bool HasSource(std::uint32_t source_id) {
    return FindP975BlockProjectionRow(source_id) != nullptr;
  }
};
}  // namespace detail

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP975(
    std::string_view body, std::string& output) {
  return detail::ConvertLevelChunk<detail::P975ChunkTarget>(body, output);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP975(
    std::string_view body, std::string& output,
    std::uint32_t* reasons = nullptr, P2225ChunkDiagnostics* diagnostics = nullptr) {
  return detail::ConvertSubChunk<detail::P975ChunkTarget>(
      body, output, reasons, diagnostics);
}

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP975ChunkControlToP2225(
    std::string_view frame, std::string& output) {
  using Status = P2225ChunkConversionStatus;
  if (frame.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
  detail::ChunkCursor cursor(frame);
  auto header = cursor.Var32();
  if (!cursor.Valid() || header > 0x3fffU) return Status::Malformed;
  auto header_size = cursor.Offset();
  auto id = header & 0x3ffU;
  if (id == 135) return Status::Unsupported;
  if (id == 129) {
    (void)cursor.Boolean();
    if (!cursor.Finished()) return Status::Malformed;
    std::string converted(frame.substr(0, header_size));
    converted.push_back('\0');
    output.swap(converted);
    return Status::Converted;
  }
  if (id != 175) return Status::Unsupported;
  auto dimension = cursor.Signed32();
  std::array<std::int32_t, 3> center;
  for (auto& axis : center) axis = cursor.Signed32();
  auto count_bytes = cursor.Take(4);
  if (!cursor.Valid()) return Status::Malformed;
  auto count = wire::little32(count_bytes);
  if (count > cursor.Remaining() / 3) return Status::Malformed;
  auto offsets = cursor.Take(static_cast<std::size_t>(count) * 3);
  if (!cursor.Finished()) return Status::Malformed;
  // Preserve packet ID and both subclient fields from the received frame.
  std::string converted(frame.substr(0, header_size));
  detail::AppendChunkSigned(converted, dimension);
  wire::appendVarUInt32(converted, count);
  if (!detail::AppendChunkBytes(converted, offsets)) return Status::TooLarge;
  for (auto axis : center)
    detail::AppendChunkFixed32(converted, std::bit_cast<std::uint32_t>(axis));
  if (converted.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKETADAPTERS_P975_CHUNK_DELIVERY_H_
