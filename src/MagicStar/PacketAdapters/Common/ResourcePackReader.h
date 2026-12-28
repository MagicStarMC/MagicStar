#ifndef MAGICSTAR_PACKET_ADAPTERS_RESOURCE_PACK_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_RESOURCE_PACK_READER_H_

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
namespace magicstar::packet_adapters {
inline constexpr std::size_t kResourcePackBodyBudget = 1024 * 1024;
enum class ResourcePackConversionStatus {
  Converted,
  InvalidBody,
  CapacityExceeded
};

namespace detail {
class ResourcePackCursor {
 public:
  explicit ResourcePackCursor(std::string_view bytes) : bytes_(bytes) {}
  bool skip(std::size_t size) {
    if (!valid_ || size > remaining()) {
      valid_ = false;
      return false;
    }
    offset_ += size;
    return true;
  }
  std::uint32_t fixed(unsigned width) {
    auto start = offset_;
    if (width > 4) {
      valid_ = false;
      return 0;
    }
    if (!skip(width)) {
      return 0;
    }
    std::uint32_t value = 0;
    for (unsigned byte = 0; byte < width; ++byte) {
      value |= static_cast<std::uint32_t>(
                   static_cast<std::uint8_t>(bytes_[start + byte]))
               << (byte * 8);
    }
    return value;
  }
  std::uint64_t fixed64() {
    auto start = offset_;
    if (!skip(8)) return 0;
    std::uint64_t value = 0;
    for (unsigned byte = 0; byte < 8; ++byte)
      value |= static_cast<std::uint64_t>(
                   static_cast<std::uint8_t>(bytes_[start + byte]))
               << (byte * 8);
    return value;
  }
  std::uint32_t var32() {
    if (!valid_) {
      return 0;
    }
    auto value = wire::readVarUInt<std::uint32_t>(bytes_, offset_);
    if (!value) {
      valid_ = false;
      return 0;
    }
    return *value;
  }
  bool boolean() {
    auto value = fixed(1);
    if (value > 1) {
      valid_ = false;
    }
    return value != 0;
  }
  std::string_view string() {
    auto size = var32();
    auto start = offset_;
    return skip(size) ? bytes_.substr(start, size) : std::string_view{};
  }
  bool count(std::uint32_t count, std::size_t minimum) {
    if (!valid_ || minimum == 0 || count > remaining() / minimum) {
      valid_ = false;
    }
    return valid_;
  }
  [[nodiscard]] bool valid() const { return valid_; }
  [[nodiscard]] bool complete() const {
    return valid_ && offset_ == bytes_.size();
  }
  [[nodiscard]] std::size_t offset() const { return offset_; }
  [[nodiscard]] std::size_t remaining() const {
    return bytes_.size() - offset_;
  }

 private:
  std::string_view bytes_;
  std::size_t offset_ = 0;
  bool valid_ = true;
};
inline constexpr std::array<std::string_view, 4> kResourcePackResponseNames{
    "cancel", "downloading", "downloadingfinished",
    "resourcepackstackfinished"};

// Keep the shared stack fields independent of the editor field's wire model.
[[nodiscard]] inline std::optional<std::uint32_t> ReadResourcePackStackPrefix(
    ResourcePackCursor& cursor) {
  cursor.boolean();
  auto packs = cursor.var32();
  if (!cursor.count(packs, 3)) return std::nullopt;
  for (std::uint32_t pack = 0; pack < packs && cursor.valid(); ++pack)
    for (unsigned text = 0; text < 3; ++text) cursor.string();
  cursor.string();
  auto experiments = cursor.fixed(4);
  if (!cursor.count(experiments, 2)) return std::nullopt;
  for (std::uint32_t experiment = 0; experiment < experiments && cursor.valid();
       ++experiment) {
    cursor.string();
    cursor.boolean();
  }
  cursor.boolean();
  return cursor.valid() ? std::optional<std::uint32_t>{packs} : std::nullopt;
}
}  // namespace detail

// Views borrow the validated body. Transfer ownership and download semantics
// belong to the native connection; these readers only establish wire structure.
struct ResourcePacksInfoView {
  std::string_view body;
  std::size_t count_offset;
  std::size_t packs_offset;
  std::uint32_t pack_count;
};
enum class PackCountEncoding { VarUInt, Little16 };
[[nodiscard]] inline std::optional<ResourcePacksInfoView> ReadResourcePacksInfo(
    std::string_view body, PackCountEncoding encoding = PackCountEncoding::VarUInt) {
  if (body.size() > kResourcePackBodyBudget) return std::nullopt;
  detail::ResourcePackCursor cursor(body);
  for (unsigned flag = 0; flag < 4; ++flag) cursor.boolean();
  cursor.skip(16);
  cursor.string();
  auto count_offset = cursor.offset();
  auto packs = encoding == PackCountEncoding::Little16 ? cursor.fixed(2) : cursor.var32();
  auto packs_offset = cursor.offset();
  if (!cursor.count(packs, 32)) return std::nullopt;
  for (std::uint32_t pack = 0; pack < packs && cursor.valid(); ++pack) {
    cursor.skip(16);
    cursor.string();
    cursor.fixed64();
    for (unsigned text = 0; text < 3; ++text) cursor.string();
    for (unsigned flag = 0; flag < 3; ++flag) cursor.boolean();
    cursor.string();
  }
  if (!cursor.complete()) return std::nullopt;
  return ResourcePacksInfoView{body, count_offset, packs_offset, packs};
}
[[nodiscard]] inline bool ReadResourcePackStack(std::string_view body) {
  if (body.size() > kResourcePackBodyBudget) return false;
  detail::ResourcePackCursor cursor(body);
  if (!detail::ReadResourcePackStackPrefix(cursor)) return false;
  cursor.boolean();
  return cursor.complete();
}
[[nodiscard]] inline std::optional<std::uint32_t> ReadResourcePackResponse(
    std::string_view body) {
  if (body.size() > kResourcePackBodyBudget) return std::nullopt;
  detail::ResourcePackCursor cursor(body);
  auto response = cursor.var32();
  if (!cursor.valid() ||
      response >= detail::kResourcePackResponseNames.size() ||
      cursor.string() != detail::kResourcePackResponseNames[response])
    return std::nullopt;
  if (response == 1) {
    auto count = cursor.var32();
    if (!cursor.count(count, 1)) return std::nullopt;
    for (std::uint32_t pack = 0; pack < count && cursor.valid(); ++pack)
      cursor.string();
  }
  return cursor.complete() ? std::optional<std::uint32_t>{response}
                           : std::nullopt;
}
// Local allocation policy, not a protocol limit on resource chunk payloads.
inline constexpr std::size_t kResourcePackChunkBodyBudget = 8 * 1024 * 1024;
struct ResourcePackDataInfoView {
  std::string_view uuid;
  std::uint32_t data_chunk_size;
  std::uint32_t chunk_count;
  std::uint64_t size;
  std::string_view hash;
  bool premium;
  std::uint8_t pack_type;
};
[[nodiscard]] inline std::optional<ResourcePackDataInfoView>
ReadResourcePackDataInfo(std::string_view body) {
  if (body.size() > kResourcePackBodyBudget) return std::nullopt;
  detail::ResourcePackCursor cursor(body);
  auto uuid = cursor.string();
  auto chunk_size = cursor.fixed(4);
  auto chunks = cursor.fixed(4);
  auto size = cursor.fixed64();
  auto hash = cursor.string();
  auto premium = cursor.boolean();
  auto type = static_cast<std::uint8_t>(cursor.fixed(1));
  if (!cursor.complete()) return std::nullopt;
  return ResourcePackDataInfoView{uuid, chunk_size, chunks, size,
                                  hash, premium,    type};
}
struct ResourcePackChunkDataView {
  std::string_view uuid;
  std::uint32_t chunk_index;
  std::uint64_t data_offset;
  std::string_view data;
};
[[nodiscard]] inline std::optional<ResourcePackChunkDataView>
ReadResourcePackChunkData(std::string_view body) {
  if (body.size() > kResourcePackChunkBodyBudget) return std::nullopt;
  detail::ResourcePackCursor cursor(body);
  auto uuid = cursor.string();
  auto index = cursor.fixed(4);
  auto offset = cursor.fixed64();
  auto data = cursor.string();
  if (!cursor.complete()) return std::nullopt;
  return ResourcePackChunkDataView{uuid, index, offset, data};
}
struct ResourcePackChunkRequestView {
  std::string_view uuid;
  std::int32_t chunk_index;
};
[[nodiscard]] inline std::optional<ResourcePackChunkRequestView>
ReadResourcePackChunkRequest(std::string_view body) {
  if (body.size() > kResourcePackBodyBudget) return std::nullopt;
  detail::ResourcePackCursor cursor(body);
  auto uuid = cursor.string();
  auto bits = cursor.fixed(4);
  if (!cursor.complete()) return std::nullopt;
  return ResourcePackChunkRequestView{uuid, std::bit_cast<std::int32_t>(bits)};
}

}  // namespace magicstar::packet_adapters
#endif  // MAGICSTAR_PACKET_ADAPTERS_RESOURCE_PACK_READER_H_
