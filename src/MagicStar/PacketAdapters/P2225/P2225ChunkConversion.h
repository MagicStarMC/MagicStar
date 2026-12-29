#ifndef MAGICSTAR_PACKETADAPTERS_P2225_CHUNK_DELIVERY_H_
#define MAGICSTAR_PACKETADAPTERS_P2225_CHUNK_DELIVERY_H_

#include <algorithm>
#include <bit>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "MagicStar/PacketAdapters/P1001/P1001ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P2225/P2225BlockProjection.h"
#include "MagicStar/PacketAdapters/P2168/P2168BlockProjection.h"
#include "MagicStar/PacketAdapters/P2193/P2193BlockProjection.h"
#include "MagicStar/PacketAdapters/P2225/P2225ChunkReader.h"

namespace magicstar::packet_adapters {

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

namespace detail {

// Only the palette prefix is shared. Write the current packet's private tail
// under the same length field without concatenating a temporary payload.
inline bool AppendSubChunkPayload(std::string& output, std::string_view storage, std::string_view tail) {
  if (storage.size() > kP2225ChunkBodyBudget || tail.size() > kP2225ChunkBodyBudget - storage.size()) return false;
  wire::appendVarUInt32(output, static_cast<std::uint32_t>(storage.size() + tail.size()));
  return AppendChunkBytes(output, storage) && (tail.empty() || AppendChunkBytes(output, tail));
}

struct P1001ChunkTarget {
  static std::optional<std::uint32_t> Project(std::uint32_t source_id) {
    return projectP2225TerrainBlockToP1001(source_id);
  }
  static bool HasSource(std::uint32_t source_id) {
    return findP2225BlockProjectionRow(source_id) != nullptr;
  }
  static void WriteLevelHeader(const P2225LevelChunkView& view, std::string& output) {
    output.append(view.position);
    wire::appendVarUInt32(output, !view.limit         ? view.count
                                  : *view.limit == -1 ? 0xffffffffU
                                                      : 0xfffffffeU);
    if (view.limit && *view.limit >= 0) {
      output.push_back(static_cast<char>(*view.limit));
      output.push_back('\0');
    }
    output.push_back('\0');
  }
  static void WriteLevel(const P2225LevelChunkView& view, std::string& output) {
    WriteLevelHeader(view, output);
    wire::appendVarUInt32(output,
                          static_cast<std::uint32_t>(view.payload.size()));
    output.append(view.payload);
  }
  static void WriteHeader(const P2225SubChunkHeaderView& view,
                          std::string& output) {
    output.push_back('\0');
    AppendChunkSigned(output, view.dimension);
    for (unsigned axis = 0; axis < 3; ++axis)
      AppendChunkSigned(output, std::bit_cast<std::int32_t>(wire::little32(
                                    view.center.substr(axis * 4, 4))));
    AppendChunkFixed32(output, view.count);
  }
  static std::uint32_t RejectionReasons(const P2225SubChunkEntryView& view) {
    std::uint32_t reasons = view.result == 0 ? 2U : 0U;
    for (const auto& map : view.maps)
      if (map.rows.has_value() != (map.type == 1)) reasons |= 16U;
    return reasons;
  }
  static bool WriteEntry(const P2225SubChunkEntryView& view,
                         std::string_view payload, std::string& output, std::string_view tail = {}) {
    if (!AppendChunkBytes(output, view.offsets)) return false;
    output.push_back(static_cast<char>(view.result));
    if (!AppendSubChunkPayload(output, payload, tail)) return false;
    for (const auto& map : view.maps) {
      output.push_back(static_cast<char>(map.type));
      if (map.rows)
        for (auto row : *map.rows)
          if (!AppendChunkBytes(output, row)) return false;
    }
    return output.size() <= kP2225ChunkBodyBudget;
  }
};

struct UncachedVarintChunkEnvelope {
  static void WriteLevel(const P2225LevelChunkView& view, std::string& output) {
    output.append(view.target_prefix);
  }
  static void WriteHeader(const P2225SubChunkHeaderView& view,
                          std::string& output) {
    output.push_back('\0');
    AppendChunkSigned(output, view.dimension);
    output.append(view.center);
    wire::appendVarUInt32(output, view.count);
  }
  template <typename HeightRowWriter>
  static bool WriteEntryWithHeightRows(const P2225SubChunkEntryView& view,
                                       std::string_view payload, std::string_view tail,
                                       std::string& output,
                                       HeightRowWriter write_height_row) {
    if (!AppendChunkBytes(output, view.offsets)) return false;
    output.push_back(static_cast<char>(view.result));
    output.push_back(static_cast<char>(view.payload.has_value()));
    if (view.payload && !AppendSubChunkPayload(output, payload, tail)) return false;
    for (const auto& map : view.maps) {
      output.push_back(static_cast<char>(map.type));
      output.push_back(static_cast<char>(map.rows.has_value()));
      if (map.rows)
        for (auto row : *map.rows)
          if (!write_height_row(output, row)) return false;
    }
    output.push_back('\0');
    return output.size() <= kP2225ChunkBodyBudget;
  }
};

struct P2168ChunkTarget : UncachedVarintChunkEnvelope {
  static std::optional<std::uint32_t> Project(std::uint32_t source_id) {
    return ProjectP2225TerrainBlockToP2168(source_id);
  }
  static bool HasSource(std::uint32_t source_id) {
    return FindP2168BlockProjectionRow(source_id) != nullptr;
  }
  static std::uint32_t RejectionReasons(const P2225SubChunkEntryView&) {
    return 0;
  }
  static bool WriteEntry(const P2225SubChunkEntryView& view,
                         std::string_view payload, std::string& output, std::string_view tail = {}) {
    return WriteEntryWithHeightRows(view, payload, tail, output, AppendChunkBytes);
  }
};

struct P2193ChunkTarget : UncachedVarintChunkEnvelope {
  static std::optional<std::uint32_t> Project(std::uint32_t source_id) {
    return ProjectP2225TerrainBlockToP2193(source_id);
  }
  static bool HasSource(std::uint32_t source_id) {
    return findP2225BlockProjectionRow(source_id) != nullptr;
  }
  static std::uint32_t RejectionReasons(const P2225SubChunkEntryView& view) {
    // Only a successful entry establishes that its bytes are v9 terrain.
    return view.result != 1 && !view.payload.value_or(std::string_view{}).empty() ? 2U : 0U;
  }
  static bool WriteEntry(const P2225SubChunkEntryView& view,
                         std::string_view payload, std::string& output, std::string_view tail = {}) {
    return WriteEntryWithHeightRows(
        view, payload, tail, output, [](std::string& bytes, std::string_view row) {
          wire::appendVarUInt32(bytes, static_cast<std::uint32_t>(row.size()));
          return AppendChunkBytes(bytes, row);
        });
  }
};

template <typename Projector>
P2225ChunkConversionStatus WriteInlineLevelChunk(const P2225LevelChunkView& view,
                                                 std::string& output, Projector project) {
  using Status = P2225ChunkConversionStatus;
  if (view.limit) return Status::Unsupported;
  // Keep the mapped storages separate until the exact framed size is known.
  std::vector<std::string> storages;
  storages.reserve(view.count);
  std::size_t mappedSize = 0;
  auto remaining = view.payload;
  for (std::uint32_t index = 0; index < view.count; ++index) {
    auto subchunk = NetworkSubChunkView::readPrefix(remaining);
    if (!subchunk) return Status::Malformed;
    auto& storage = storages.emplace_back();
    if (!subchunk->rewritePalettePrefix(project, storage))
      return Status::Unsupported;
    if (storage.size() > kP2225ChunkBodyBudget - mappedSize) return Status::TooLarge;
    mappedSize += storage.size();
    remaining.remove_prefix(subchunk->consumedBytes());
  }
  // The biome palettes, border blocks and block entities follow all block
  // storages. The target uses the same tail as in subchunk request mode.
  if (remaining.empty()) return Status::Malformed;
  const auto payloadSize = mappedSize + remaining.size();
  if (payloadSize > kP2225ChunkBodyBudget) return Status::TooLarge;
  std::string length;
  wire::appendVarUInt32(length, static_cast<std::uint32_t>(payloadSize));
  const auto framedSize = output.size() + view.payload_header.size() + length.size() + payloadSize;
  if (framedSize > kP2225ChunkBodyBudget) return Status::TooLarge;

  output.reserve(framedSize);
  output.append(view.payload_header);
  output.append(length);
  for (const auto& storage : storages)
    output.append(storage);
  output.append(remaining);
  return Status::Converted;
}

template <typename Target, typename Projector = decltype(&Target::Project)>
P2225ChunkConversionStatus ConvertLevelChunk(std::string_view body,
                                             std::string& output, Projector project = Target::Project) {
  using Status = P2225ChunkConversionStatus;
  if (body.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
  auto view = ReadP2225LevelChunk(body);
  if (!view) return Status::Malformed;
  if (view->cached || !view->hashes.empty() || view->biome_update)
    return Status::Unsupported;
  std::string converted;
  if (view->count == 0) {
    if constexpr (std::is_base_of_v<UncachedVarintChunkEnvelope, Target>) {
      if (body.data() == output.data() && body.size() == output.size()) {
        // The modern request-mode body is the validated prefix before the biome flag.
        output.resize(view->target_prefix.size());
        return Status::Converted;
      }
    }
    Target::WriteLevel(*view, converted);
  } else if constexpr (std::is_same_v<Target, P1001ChunkTarget>) {
    return Status::Unsupported;
  } else {
    // Legacy clients expect only the cache flag between count and length.
    // Keep the replacement header alive while the inline writer maps the payload.
    std::string legacyHeader;
    if constexpr (std::is_base_of_v<P1001ChunkTarget, Target>) {
      Target::WriteLevelHeader(*view, legacyHeader);
      view->payload_header = legacyHeader;
    }
    auto status = WriteInlineLevelChunk(*view, converted, project);
    if (status != Status::Converted) return status;
  }
  if (converted.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
  output.swap(converted);
  return Status::Converted;
}

template <typename Target, typename Projector = decltype(&Target::Project)>
P2225ChunkConversionStatus ConvertSubChunk(std::string_view body,
                                           std::string& output,
                                           std::uint32_t* rejection_reasons,
                                           P2225ChunkDiagnostics* diagnostics,
                                           Projector project = Target::Project) {
  using Status = P2225ChunkConversionStatus;
  P2225ChunkDiagnostics details;
  std::uint32_t reasons = 0;
  auto finish = [&](Status status, P2225ChunkFailure failure) {
    details.failure = failure;
    if (diagnostics) *diagnostics = details;
    if (rejection_reasons) *rejection_reasons = reasons;
    return status;
  };
  if (body.size() > kP2225ChunkBodyBudget)
    return finish(Status::TooLarge, P2225ChunkFailure::Budget);
  ChunkCursor cursor(body);
  auto header = ReadP2225SubChunkHeader(cursor);
  reasons = header.cached ? 1U : 0U;
  details.entryCount = header.count;
  if (!cursor.Valid() || header.count > cursor.Remaining() / 10)
    return finish(Status::Malformed, P2225ChunkFailure::Malformed);
  constexpr bool legacyEnvelope = std::is_base_of_v<P1001ChunkTarget, Target>;
  constexpr bool targetChecksStorage = requires(const P2225SubChunkEntryView& entry,
                                                const NetworkSubChunkView* storage) {
    Target::RejectionReasons(entry, storage);
  };
  constexpr bool targetReviewsTail = requires(const P2225SubChunkHeaderView& header,
                                               const P2225SubChunkEntryView& entry,
                                               const NetworkSubChunkView& storage,
                                               std::string_view tail) {
    Target::ProjectReviewedTail(header, entry, storage, tail);
  };
  static_assert(!targetReviewsTail || targetChecksStorage);
  const auto centerY = legacyEnvelope
      ? std::bit_cast<std::int32_t>(wire::little32(header.center.substr(4, 4))) : 0;
  bool mismatchedY = false;
  std::string converted;
  Target::WriteHeader(header, converted);
  for (std::uint32_t index = 0; index < header.count; ++index) {
    details.entryIndex = index;
    details.payloadBytes = 0;
    details.rewrite = {};
    // Project only fully parsed entries; diagnostics describe verified stages.
    auto entry = ReadP2225SubChunkEntry(cursor);
    if (!entry) return finish(Status::Malformed, P2225ChunkFailure::Malformed);
    auto payload = entry->payload.value_or(std::string_view{});
    const auto sourcePayloadSize = payload.size();
    details.payloadBytes = sourcePayloadSize;
    if constexpr (!targetChecksStorage)
      reasons |= Target::RejectionReasons(*entry);
    const bool hasStorage = entry->result == 1 && entry->payload.has_value();
    // Old strict targets check the storage extent (and sometimes section Y).
    // Use the same validated view for those checks and the palette rewrite:
    // a second read would revalidate the same packed indices and palette.
    const auto view = hasStorage ? NetworkSubChunkView::readPrefix(payload) : std::nullopt;
    std::optional<std::string> reviewedTail;
    if constexpr (targetReviewsTail) {
      if (view && view->consumedBytes() < payload.size()) {
        const auto sourceTail = payload.substr(view->consumedBytes());
        reviewedTail = Target::ProjectReviewedTail(header, *entry, *view, sourceTail);
        // A verified projection retains the real entity. An empty result
        // cannot convert an otherwise unsupported tail into no entity.
        if (reviewedTail && (reviewedTail->empty() || reviewedTail->size() > sourceTail.size()))
          reviewedTail.reset();
      }
    }
    if constexpr (targetChecksStorage) {
      if (reviewedTail) {
        // The target's existing no-opaque-tail rule still applies unless
        // the entire original tail was verified and has a replacement.
        auto storageOnly = *entry;
        storageOnly.payload = payload.substr(0, view->consumedBytes());
        reasons |= Target::RejectionReasons(storageOnly, &*view);
      } else {
        reasons |= Target::RejectionReasons(*entry, view ? &*view : nullptr);
      }
    }
    if (!entry->payload && entry->result == 1) reasons |= 4U;
    if (entry->blob) reasons |= 32U;
    std::string mapped_payload;
    if (hasStorage) {
      if (!view) return finish(Status::Malformed, P2225ChunkFailure::Malformed);
      if constexpr (legacyEnvelope) {
        // The legacy reader also checks the envelope's coordinate against
        // storage. Palette projection preserves the slots and packed indices.
        const auto relativeY = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(entry->offsets[1]));
        mismatchedY |= static_cast<std::int64_t>(centerY) + relativeY != view->absoluteY();
      }
      if (!view->rewritePalettes(project, mapped_payload,
                                 &details.rewrite)) {
        if (details.rewrite.failure ==
            NetworkSubChunkRewriteFailure::OutputBudget)
          return finish(Status::TooLarge, P2225ChunkFailure::Budget);
        reasons |= 8U;
        return finish(Status::Unsupported,
                      Target::HasSource(details.rewrite.sourceId)
                          ? P2225ChunkFailure::UnrepresentableTarget
                          : P2225ChunkFailure::MissingSource);
      }
      if constexpr (targetReviewsTail) {
        if (reviewedTail) {
          // The palette writer preserved the original tail byte-for-byte.
          // Replace only that exact suffix, never the packed block prefix.
          const auto sourceTail = payload.substr(view->consumedBytes());
          if (!mapped_payload.ends_with(sourceTail))
            return finish(Status::Malformed, P2225ChunkFailure::Malformed);
          mapped_payload.resize(mapped_payload.size() - sourceTail.size());
          mapped_payload.append(*reviewedTail); // Cannot grow beyond the checked budget.
        }
      }
      payload = mapped_payload;
    }
    if constexpr (!std::is_same_v<Target, P1001ChunkTarget>) {
      // A non-expanding first payload makes the bounded source size a useful
      // estimate for the aggregate modern envelope.
      if (index == 0 && header.count > 1 && reasons == 0 &&
          payload.size() <= sourcePayloadSize) {
        // Leave room for changes in the one-to-five-byte payload length fields.
        constexpr std::size_t maxLengthFieldGrowth = 4;
        const auto headroom = std::min(kP2225ChunkBodyBudget - body.size(),
                                       header.count * maxLengthFieldGrowth);
        converted.reserve(body.size() + headroom);
      }
    }
    if (!Target::WriteEntry(*entry, payload, converted))
      return finish(Status::TooLarge, P2225ChunkFailure::Budget);
  }
  if (!cursor.Finished())
    return finish(Status::Malformed, P2225ChunkFailure::Malformed);
  if (reasons != 0)
    return finish(Status::Unsupported, P2225ChunkFailure::UnsupportedEnvelope);
  if (mismatchedY)
    return finish(Status::Malformed, P2225ChunkFailure::Malformed);
  output.swap(converted);
  return finish(Status::Converted, P2225ChunkFailure::None);
}

inline P2225ChunkConversionStatus ConvertChunkControl(std::string_view frame,
                                                      std::string& output) {
  using Status = P2225ChunkConversionStatus;
  if (frame.size() > kP2225ChunkBodyBudget) return Status::TooLarge;
  ChunkCursor cursor(frame);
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
  if (!ValidateSubChunkRequestBody(frame.substr(header_size))) return Status::Malformed;
  std::string converted(frame);
  output.swap(converted);
  return Status::Converted;
}

}  // namespace detail

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP1001(
    std::string_view body, std::string& output) {
  return detail::ConvertLevelChunk<detail::P1001ChunkTarget>(body, output);
}
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP2168(
    std::string_view body, std::string& output) {
  return detail::ConvertLevelChunk<detail::P2168ChunkTarget>(body, output);
}
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225LevelChunkToP2193(
    std::string_view body, std::string& output) {
  return detail::ConvertLevelChunk<detail::P2193ChunkTarget>(body, output);
}
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP1001(
    std::string_view body, std::string& output,
    std::uint32_t* reasons = nullptr,
    P2225ChunkDiagnostics* diagnostics = nullptr) {
  return detail::ConvertSubChunk<detail::P1001ChunkTarget>(
      body, output, reasons, diagnostics);
}
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP2168(
    std::string_view body, std::string& output,
    std::uint32_t* reasons = nullptr,
    P2225ChunkDiagnostics* diagnostics = nullptr) {
  return detail::ConvertSubChunk<detail::P2168ChunkTarget>(
      body, output, reasons, diagnostics);
}
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225SubChunkToP2193(
    std::string_view body, std::string& output) {
  return detail::ConvertSubChunk<detail::P2193ChunkTarget>(body, output,
                                                        nullptr, nullptr);
}
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP1001ChunkControlToP2225(
    std::string_view frame, std::string& output) {
  return detail::ConvertChunkControl(frame, output);
}
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2168ChunkControlToP2225(
    std::string_view frame, std::string& output) {
  return detail::ConvertChunkControl(frame, output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKETADAPTERS_P2225_CHUNK_DELIVERY_H_
