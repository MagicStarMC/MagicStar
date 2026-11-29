#pragma once

#include <bit>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2225/P2225CreativeContentReader.h"

namespace magicstar::packet_adapters {

struct P2225CreativeContentDiagnostics {
  std::uint32_t firstUnavailableBlockRuntimeId = 0;
  std::int32_t firstUnavailableItemNetworkId = 0;
  std::uint32_t unavailableBlockCount = 0;
  bool firstUnavailableBlockKnownSource = false;
  std::uint32_t filteredEntryCount = 0;
  std::uint32_t filteredGroupIconCount = 0;
};

namespace detail {
enum class P2225CreativeItemStatus {
  Representable,
  KnownUnavailable,
  UnknownSource,
  Malformed
};

struct P2225CreativeItem {
  P2225CreativeItemStatus status = P2225CreativeItemStatus::Malformed;
  std::string_view itemId;
  std::string_view countAndMetadata;
  std::string_view userData;
  std::uint32_t targetBlockId = 0;
  bool air = false;
};

inline P2225CreativeItem parseP2225CreativeItem(
    const P2225ItemView& source,
    P2225CreativeContentDiagnostics* diagnostics = nullptr) {
  P2225CreativeItem item;
  auto itemId = source.item_id;
  auto blockId = source.block_network_id;
  item.itemId = source.item_id_bytes;
  item.countAndMetadata = source.count_and_metadata_bytes;
  item.userData = source.user_data_bytes;
  item.status = P2225CreativeItemStatus::Representable;
  // Native Cereal retains every field for air; the legacy Item stops after its
  // zero ID.
  item.air = itemId == 0;
  if (item.air) {
    return item;
  }
  auto mapped = blockId == 0 ? std::optional<std::uint32_t>{0}
                             : projectP2225BlockNetworkIdToP1001(
                                   std::bit_cast<std::uint32_t>(blockId));
  if (!mapped) {
    auto source = std::bit_cast<std::uint32_t>(blockId);
    auto knownSource = findP2225BlockProjectionRow(source) != nullptr;
    item.status = knownSource ? P2225CreativeItemStatus::KnownUnavailable
                              : P2225CreativeItemStatus::UnknownSource;
    if (diagnostics) {
      if (diagnostics->unavailableBlockCount == 0) {
        diagnostics->firstUnavailableBlockRuntimeId = source;
        diagnostics->firstUnavailableItemNetworkId = itemId;
        diagnostics->firstUnavailableBlockKnownSource = knownSource;
      }
      ++diagnostics->unavailableBlockCount;
    }
  }
  item.targetBlockId = mapped.value_or(0);
  return item;
}

inline P2225CreativeItem parseP2225CreativeItem(
    P2225InventoryCursor& cursor,
    P2225CreativeContentDiagnostics* diagnostics = nullptr) {
  P2225ItemView source;
  if (!ReadP2225Item(cursor, source)) {
    return {};
  }
  return parseP2225CreativeItem(source, diagnostics);
}

inline void writeP1001CreativeItem(P2225InventoryWriter& writer,
                                   P2225CreativeItem const& item) {
  writer.append(item.itemId);
  if (item.air) {
    return;
  }
  writer.append(item.countAndMetadata);
  // Projection IDs are uint32 bit patterns, while Creative Item uses signed
  // zigzag on the wire.
  auto bits = item.targetBlockId;
  writer.var32((bits << 1) ^ (0U - (bits >> 31)));
  writer.append(item.userData);
}
}  // namespace detail

[[nodiscard]] inline P2225InventoryConversionStatus
convertP2225CreativeContentToP1001(
    std::string_view body, std::string& output,
    P2225CreativeContentDiagnostics* diagnostics = nullptr) {
  using Status = P2225InventoryConversionStatus;
  if (body.size() > kP2225InventoryBodyBudget) {
    return Status::TooLarge;
  }
  detail::P2225InventoryCursor cursor(body);
  detail::P2225InventoryWriter writer;
  P2225CreativeContentDiagnostics parsedDiagnostics;
  auto itemDiagnostics = diagnostics ? &parsedDiagnostics : nullptr;
  bool unsupported = false;
  detail::P2225InventoryWriter entryWriter;
  std::uint32_t retainedEntries = 0;
  struct Visitor {
    detail::P2225InventoryWriter& writer;
    detail::P2225InventoryWriter& entryWriter;
    P2225CreativeContentDiagnostics& parsedDiagnostics;
    P2225CreativeContentDiagnostics* itemDiagnostics;
    bool& unsupported;
    std::uint32_t& retainedEntries;
    void BeginGroups(std::uint32_t, std::string_view bytes) {
      writer.append(bytes);
    }
    void BeginEntries(std::uint32_t, std::string_view) {}
    void Group(const detail::P2225CreativeGroupView& group) {
      writer.append(group.category_bytes);
      writer.append(std::string_view("\0\0\0", 3));
      writer.append(group.name_bytes);
      auto item = detail::parseP2225CreativeItem(group.icon, itemDiagnostics);
      switch (item.status) {
        case detail::P2225CreativeItemStatus::Malformed:
          break;
        case detail::P2225CreativeItemStatus::UnknownSource:
          unsupported = true;
          break;
        case detail::P2225CreativeItemStatus::KnownUnavailable:
          // P1001 supports anonymous groups with no icon; preserve every group
          // index.
          writer.zero();
          ++parsedDiagnostics.filteredGroupIconCount;
          break;
        case detail::P2225CreativeItemStatus::Representable:
          detail::writeP1001CreativeItem(writer, item);
          break;
      }
    }
    void Entry(const detail::P2225CreativeEntryView& entry) {
      auto item = detail::parseP2225CreativeItem(entry.item, itemDiagnostics);
      if (item.status == detail::P2225CreativeItemStatus::UnknownSource) {
        unsupported = true;
      } else if (item.status ==
                 detail::P2225CreativeItemStatus::KnownUnavailable) {
        ++parsedDiagnostics.filteredEntryCount;
      } else {
        entryWriter.append(entry.creative_network_id_bytes);
        detail::writeP1001CreativeItem(entryWriter, item);
        entryWriter.append(entry.group_index_bytes);
        ++retainedEntries;
      }
    }
  } visitor{writer,          entryWriter, parsedDiagnostics,
            itemDiagnostics, unsupported, retainedEntries};
  if (!detail::ReadP2225CreativeContent(cursor, visitor)) {
    return Status::Malformed;
  }
  std::string entryBytes;
  auto status = entryWriter.finish(cursor, unsupported, entryBytes);
  if (status == Status::Converted) {
    writer.var32(retainedEntries);
    writer.append(entryBytes);
    status = writer.finish(cursor, false, output);
  }
  // Publish only complete-body evidence, including when projection rejects a
  // valid packet.
  if (diagnostics && status != Status::Malformed) {
    *diagnostics = parsedDiagnostics;
  }
  return status;
}

}  // namespace magicstar::packet_adapters
