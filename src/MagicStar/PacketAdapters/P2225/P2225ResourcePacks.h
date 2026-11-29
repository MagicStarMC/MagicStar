#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/ResourcePackReader.h"

namespace magicstar::packet_adapters {

[[nodiscard]] inline ResourcePackConversionStatus
convertP2225ResourcePacksInfoToP1001(std::string_view body,
                                     std::string& output) {
  if (body.size() > kResourcePackBodyBudget) {
    return ResourcePackConversionStatus::CapacityExceeded;
  }
  auto view = ReadResourcePacksInfo(body);
  if (!view || view->pack_count > 65535)
    return ResourcePackConversionStatus::InvalidBody;
  auto countOffset = view->count_offset;
  auto packsOffset = view->packs_offset;
  auto count = view->pack_count;
  auto size = countOffset + 2 + body.size() - packsOffset;
  if (size > kResourcePackBodyBudget) {
    return ResourcePackConversionStatus::CapacityExceeded;
  }
  std::string converted(body.substr(0, countOffset));
  converted.push_back(static_cast<char>(count));
  converted.push_back(static_cast<char>(count >> 8));
  converted.append(body.substr(packsOffset));
  output.swap(converted);
  return ResourcePackConversionStatus::Converted;
}

[[nodiscard]] inline bool validateP2225ResourcePackStack(
    std::string_view body) {
  return ReadResourcePackStack(body);
}

[[nodiscard]] inline ResourcePackConversionStatus
convertP1001ResourcePackResponseToP2225(std::string_view frame,
                                        std::string& output) {
  if (frame.size() > kResourcePackBodyBudget) {
    return ResourcePackConversionStatus::CapacityExceeded;
  }
  detail::ResourcePackCursor cursor(frame);
  auto header = cursor.var32();
  auto bodyOffset = cursor.offset();
  if (!cursor.valid() || header > 0x3fffU || (header & 0x3ffU) != 8) {
    return ResourcePackConversionStatus::InvalidBody;
  }
  auto response = cursor.fixed(1);
  auto count = cursor.fixed(2);
  auto stringsOffset = cursor.offset();
  if (response < 1 || response > 4 || (response != 2 && count != 0) ||
      !cursor.count(count, 1)) {
    return ResourcePackConversionStatus::InvalidBody;
  }
  for (std::uint32_t pack = 0; pack < count && cursor.valid(); ++pack) {
    cursor.string();
  }
  if (!cursor.complete()) {
    return ResourcePackConversionStatus::InvalidBody;
  }
  std::string converted(frame.substr(0, bodyOffset));
  wire::appendVarUInt32(converted, response - 1);
  auto name = detail::kResourcePackResponseNames[response - 1];
  wire::appendVarUInt32(converted, static_cast<std::uint32_t>(name.size()));
  converted.append(name);
  if (response == 2) {
    wire::appendVarUInt32(converted, count);
    converted.append(frame.substr(stringsOffset));
  }
  if (converted.size() > kResourcePackBodyBudget) {
    return ResourcePackConversionStatus::CapacityExceeded;
  }
  output.swap(converted);
  return ResourcePackConversionStatus::Converted;
}

[[nodiscard]] inline std::optional<std::uint32_t>
validateP2225ResourcePackResponse(std::string_view body) {
  return ReadResourcePackResponse(body);
}

}  // namespace magicstar::packet_adapters
