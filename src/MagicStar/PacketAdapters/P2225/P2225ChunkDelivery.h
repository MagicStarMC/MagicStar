#ifndef MAGICSTAR_PACKETADAPTERS_LEGACY_P2225_CHUNK_DELIVERY_H_
#define MAGICSTAR_PACKETADAPTERS_LEGACY_P2225_CHUNK_DELIVERY_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225ChunkConversion.h"

namespace magicstar::packet_adapters {
namespace detail {
// Existing packet probes share the same bounded canonical reader.
class P2225ChunkCursor : public ChunkCursor {
 public:
  explicit P2225ChunkCursor(std::string_view bytes) : ChunkCursor(bytes) {}
  std::uint32_t var32() { return Var32(); }
  std::uint64_t var64() { return Var64(); }
  std::int32_t signed32() { return Signed32(); }
  std::string_view take(std::size_t count) { return Take(count); }
  std::uint8_t byte() { return Byte(); }
  bool boolean() { return Boolean(); }
  std::string_view slice() { return Slice(); }
  bool valid() const { return Valid(); }
  bool finished() const { return Finished(); }
  std::size_t offset() const { return Offset(); }
  std::size_t remaining() const { return Remaining(); }
};
inline void appendP2225ChunkSigned(std::string& bytes, std::int32_t value) {
  AppendChunkSigned(bytes, value);
}
inline void appendP2225ChunkFixed32(std::string& bytes, std::uint32_t value) {
  AppendChunkFixed32(bytes, value);
}
}  // namespace detail

[[nodiscard]] inline P2225ChunkConversionStatus convertP1001ChunkControlToP2225(
    std::string_view frame, std::string& output) {
  return ConvertP1001ChunkControlToP2225(frame, output);
}
[[nodiscard]] inline P2225ChunkConversionStatus convertP2225LevelChunkToP1001(
    std::string_view body, std::string& output) {
  return ConvertP2225LevelChunkToP1001(body, output);
}
[[nodiscard]] inline P2225ChunkConversionStatus convertP2225SubChunkToP1001(
    std::string_view body, std::string& output,
    std::uint32_t* rejectionReasons = nullptr,
    P2225ChunkDiagnostics* diagnostics = nullptr) {
  return ConvertP2225SubChunkToP1001(body, output, rejectionReasons,
                                     diagnostics);
}
}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKETADAPTERS_LEGACY_P2225_CHUNK_DELIVERY_H_
