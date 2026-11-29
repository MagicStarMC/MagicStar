#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_DIAGNOSTICS_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_DIAGNOSTICS_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P2225/P2225Diagnostics.h"
#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline bool ConvertP2168DiagnosticsToP2225(
    std::string_view body, std::string& target) {
  constexpr std::size_t kBodyBudget = 1024 * 1024;
  constexpr std::size_t kMemoryCounterBytes = 1 + 8;
  constexpr std::uint8_t kPersonaTextures = 58;
  constexpr std::uint8_t kLastP2168MemoryCategory = 110;
  if (body.size() > kBodyBudget) return false;

  detail::P2225InventoryCursor cursor(body);
  std::string converted(cursor.take(detail::kDiagnosticsTimingBytes));
  converted.reserve(body.size());
  const auto memory_count = cursor.var32();
  if (!cursor.countFits(memory_count, kMemoryCounterBytes)) return false;
  const auto counters = cursor.take(memory_count * kMemoryCounterBytes);
  auto retained_count = memory_count;
  for (std::size_t offset = 0; offset < counters.size();
       offset += kMemoryCounterBytes) {
    const auto category = static_cast<std::uint8_t>(counters[offset]);
    if (category > kLastP2168MemoryCategory) return false;
    if (category == kPersonaTextures) --retained_count;
  }
  wire::appendVarUInt32(converted, retained_count);
  for (std::size_t offset = 0; offset < counters.size();
       offset += kMemoryCounterBytes) {
    const auto category = static_cast<std::uint8_t>(counters[offset]);
    // 2225 removed PersonaTextures and shifted the following categories down.
    if (category == kPersonaTextures) continue;
    converted.push_back(static_cast<char>(category - (category > kPersonaTextures)));
    converted.append(counters.substr(offset + 1, kMemoryCounterBytes - 1));
  }

  const auto entity_count = cursor.var32();
  if (!cursor.countFits(entity_count, 11)) return false;
  wire::appendVarUInt32(converted, entity_count);
  for (std::uint32_t i = 0; i < entity_count; ++i) {
    const auto offset = cursor.offset();
    detail::ReadDiagnosticsEntityTimingPrefix(cursor);
    converted.append(cursor.since(offset));
    converted.append(2, '\0');  // 2168 reports neither position nor dimension.
  }

  const auto systems_offset = cursor.offset();
  if (!detail::ReadDiagnosticsNamedRecords(cursor, detail::kDiagnosticsSystemTimingBytes))
    return false;
  converted.append(cursor.since(systems_offset));

  const auto categories_offset = cursor.offset();
  // The 26.40 runtime includes the presence flag even for empty diagnostics.
  if (cursor.boolean() &&
      !detail::ReadDiagnosticsNamedRecords(cursor, detail::kDiagnosticsSystemCategoryBytes))
    return false;
  converted.append(cursor.since(categories_offset));

  const auto scopes_offset = cursor.offset();
  if (!detail::ReadDiagnosticsWhiskerScopes(cursor) || !cursor.finished()) return false;
  converted.append(cursor.since(scopes_offset));
  if (converted.size() > kBodyBudget) return false;
  target.swap(converted);
  return true;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_DIAGNOSTICS_H_
