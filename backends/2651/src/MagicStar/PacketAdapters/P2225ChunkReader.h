#ifndef MAGICSTAR_PACKETADAPTERS_P2225_CHUNK_READER_H_
#define MAGICSTAR_PACKETADAPTERS_P2225_CHUNK_READER_H_

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/NetworkSubChunkView.h"
#include "MagicStar/PacketAdapters/PacketWire.h"

namespace magicstar::packet_adapters {

enum class P2225ChunkConversionStatus {
  Converted,
  Malformed,
  Unsupported,
  TooLarge
};
enum class P2225ChunkFailure {
  None,
  MissingSource,
  UnrepresentableTarget,
  Budget,
  Malformed,
  UnsupportedEnvelope
};
struct P2225ChunkDiagnostics {
  P2225ChunkFailure failure = P2225ChunkFailure::None;
  std::uint32_t entryIndex = 0;
  std::uint32_t entryCount = 0;
  std::size_t payloadBytes = 0;
  NetworkSubChunkRewriteDiagnostics rewrite;
};
inline constexpr std::size_t kP2225ChunkBodyBudget = 8U * 1024U * 1024U;

namespace detail {

class ChunkCursor {
 public:
  explicit ChunkCursor(std::string_view bytes) : bytes_(bytes) {}
  std::uint32_t Var32() { return Var<std::uint32_t>(); }
  std::uint64_t Var64() { return Var<std::uint64_t>(); }
  std::int32_t Signed32() {
    auto value = Var32();
    return std::bit_cast<std::int32_t>((value >> 1) ^ (0U - (value & 1U)));
  }
  std::string_view Take(std::size_t count) {
    if (!valid_ || count > Remaining()) {
      valid_ = false;
      return {};
    }
    auto bytes = bytes_.substr(offset_, count);
    offset_ += count;
    return bytes;
  }
  std::uint8_t Byte() {
    auto bytes = Take(1);
    return bytes.empty() ? 0 : static_cast<std::uint8_t>(bytes[0]);
  }
  bool Boolean() {
    auto value = Byte();
    if (value > 1) valid_ = false;
    return value != 0;
  }
  std::string_view Slice() {
    auto length = Var32();
    return Take(length);
  }
  bool Valid() const { return valid_; }
  bool Finished() const { return valid_ && offset_ == bytes_.size(); }
  std::size_t Offset() const { return offset_; }
  std::size_t Remaining() const { return bytes_.size() - offset_; }
  std::string_view Consumed() const { return bytes_.substr(0, offset_); }

 private:
  template <typename Integer>
  Integer Var() {
    if (!valid_) return 0;
    auto value = wire::readVarUInt<Integer>(bytes_, offset_);
    if (!value) {
      valid_ = false;
      return 0;
    }
    return *value;
  }
  std::string_view bytes_;
  std::size_t offset_ = 0;
  bool valid_ = true;
};

inline void AppendChunkSigned(std::string& bytes, std::int32_t value) {
  auto bits = std::bit_cast<std::uint32_t>(value);
  wire::appendVarUInt32(bytes, (bits << 1) ^ (0U - (bits >> 31)));
}
inline void AppendChunkFixed32(std::string& bytes, std::uint32_t value) {
  for (unsigned index = 0; index < 4; ++index)
    bytes.push_back(static_cast<char>(value >> (index * 8)));
}
inline bool AppendChunkBytes(std::string& output, std::string_view bytes) {
  if (output.size() > kP2225ChunkBodyBudget ||
      bytes.size() > kP2225ChunkBodyBudget - output.size())
    return false;
  output.append(bytes);
  return true;
}

struct LevelChunkEnvelopeView {
  std::string_view position;
  std::uint32_t count = 0;
  std::optional<std::int32_t> limit;
  bool cached = false;
  std::string_view hashes;
  std::string_view payload_header;
  std::string_view payload;
};
inline std::optional<LevelChunkEnvelopeView> ReadLevelChunkEnvelope(
    ChunkCursor& cursor) {
  LevelChunkEnvelopeView view;
  for (unsigned field = 0; field < 3; ++field) (void)cursor.Signed32();
  view.position = cursor.Consumed();
  view.count = cursor.Var32();
  if (cursor.Boolean()) view.limit = cursor.Signed32();
  view.cached = cursor.Boolean();
  auto hash_count = cursor.Var32();
  if (!cursor.Valid() || hash_count > cursor.Remaining() / 8)
    return std::nullopt;
  view.hashes = cursor.Take(static_cast<std::size_t>(hash_count) * 8);
  view.payload_header = cursor.Consumed();
  view.payload = cursor.Slice();
  if (!cursor.Valid() || view.count > 64 ||
      (view.limit && (*view.limit < -1 || *view.limit > 64)))
    return std::nullopt;
  return view;
}

struct P2225LevelChunkView : LevelChunkEnvelopeView {
  bool biome_update = false;
  std::string_view target_prefix;
};
inline std::optional<P2225LevelChunkView> ReadP2225LevelChunk(
    std::string_view body) {
  ChunkCursor cursor(body);
  const auto envelope = ReadLevelChunkEnvelope(cursor);
  if (!envelope) return std::nullopt;
  const auto target_prefix = cursor.Consumed();
  const auto biome_update = cursor.Boolean();
  if (!cursor.Finished()) return std::nullopt;
  return P2225LevelChunkView{*envelope, biome_update, target_prefix};
}

struct P2225HeightMapView {
  std::uint8_t type = 0;
  std::optional<std::array<std::string_view, 16>> rows;
};
struct P2225SubChunkEntryView {
  std::string_view offsets;
  std::uint8_t result = 0;
  std::size_t payload_length_offset = 0;
  std::optional<std::string_view> payload;
  std::array<P2225HeightMapView, 2> maps;
  std::optional<std::string_view> blob;
};
struct P2225SubChunkHeaderView {
  bool cached = false;
  std::int32_t dimension = 0;
  std::string_view center;
  std::uint32_t count = 0;
};
inline P2225SubChunkHeaderView ReadP2225SubChunkHeader(ChunkCursor& cursor) {
  P2225SubChunkHeaderView view;
  view.cached = cursor.Boolean();
  view.dimension = cursor.Signed32();
  view.center = cursor.Take(12);
  view.count = cursor.Var32();
  return view;
}
inline std::optional<P2225SubChunkEntryView> ReadP2225SubChunkEntry(
    ChunkCursor& cursor) {
  P2225SubChunkEntryView view;
  view.offsets = cursor.Take(3);
  view.result = cursor.Byte();
  if (view.result > 6) return std::nullopt;
  if (cursor.Boolean()) {
    view.payload_length_offset = cursor.Offset();
    view.payload = cursor.Slice();
  }
  for (auto& map : view.maps) {
    map.type = cursor.Byte();
    auto present = cursor.Boolean();
    if (map.type > 4) return std::nullopt;
    if (present) {
      map.rows.emplace();
      for (auto& row : *map.rows) {
        if (cursor.Var32() != 16 || !cursor.Valid()) return std::nullopt;
        row = cursor.Take(16);
      }
    }
  }
  if (cursor.Boolean()) view.blob = cursor.Take(8);
  if (!cursor.Valid()) return std::nullopt;
  return view;
}

}  // namespace detail

[[nodiscard]] inline bool ValidateSubChunkRequestBody(std::string_view body) {
  if (body.size() > kP2225ChunkBodyBudget) return false;
  detail::ChunkCursor cursor(body);
  (void)cursor.Signed32();
  auto count = cursor.Var32();
  if (!cursor.Valid() || cursor.Remaining() < 12 ||
      count > (cursor.Remaining() - 12) / 3)
    return false;
  (void)cursor.Take(static_cast<std::size_t>(count) * 3);
  (void)cursor.Take(12);
  return cursor.Finished();
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKETADAPTERS_P2225_CHUNK_READER_H_
