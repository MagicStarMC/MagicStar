#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_RESOURCE_PACKS_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_RESOURCE_PACKS_H_

#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/Common/ResourcePackReader.h"
namespace magicstar::packet_adapters {
[[nodiscard]] inline ResourcePackConversionStatus
ConvertP2225ResourcePacksInfoToP2168(std::string_view body,
                                     std::string& output) {
  if (body.size() > kResourcePackBodyBudget)
    return ResourcePackConversionStatus::CapacityExceeded;
  if (!ReadResourcePacksInfo(body))
    return ResourcePackConversionStatus::InvalidBody;
  std::string converted(body);
  output.swap(converted);
  return ResourcePackConversionStatus::Converted;
}
[[nodiscard]] inline ResourcePackConversionStatus
ConvertP2225ResourcePackStackToP2168(std::string_view body,
                                     std::string& output) {
  if (body.size() > kResourcePackBodyBudget)
    return ResourcePackConversionStatus::CapacityExceeded;
  if (!ReadResourcePackStack(body))
    return ResourcePackConversionStatus::InvalidBody;
  std::string converted(body);
  output.swap(converted);
  return ResourcePackConversionStatus::Converted;
}
[[nodiscard]] inline ResourcePackConversionStatus
ConvertP2225ResourcePackDataInfoToP2168(std::string_view body,
                                        std::string& output) {
  if (body.size() > kResourcePackBodyBudget)
    return ResourcePackConversionStatus::CapacityExceeded;
  if (!ReadResourcePackDataInfo(body))
    return ResourcePackConversionStatus::InvalidBody;
  std::string converted(body);
  output.swap(converted);
  return ResourcePackConversionStatus::Converted;
}
[[nodiscard]] inline ResourcePackConversionStatus
ConvertP2225ResourcePackChunkDataToP2168(std::string_view body,
                                         std::string& output) {
  if (body.size() > kResourcePackChunkBodyBudget)
    return ResourcePackConversionStatus::CapacityExceeded;
  if (!ReadResourcePackChunkData(body))
    return ResourcePackConversionStatus::InvalidBody;
  std::string converted(body);
  output.swap(converted);
  return ResourcePackConversionStatus::Converted;
}
[[nodiscard]] inline ResourcePackConversionStatus
ConvertP2168ResourcePackResponseFrameToP2225(std::string_view frame,
                                             std::string& output) {
  // Keep the shared conservative three-byte allowance for the frame header.
  if (frame.size() > kResourcePackBodyBudget)
    return ResourcePackConversionStatus::CapacityExceeded;
  detail::ResourcePackCursor cursor(frame);
  auto header = cursor.var32();
  if (!cursor.valid() || header > 0x3fffU || (header & 0x3ffU) != 8)
    return ResourcePackConversionStatus::InvalidBody;
  auto body = frame.substr(cursor.offset());
  if (body.size() > kResourcePackBodyBudget - 3)
    return ResourcePackConversionStatus::CapacityExceeded;
  if (!ReadResourcePackResponse(body))
    return ResourcePackConversionStatus::InvalidBody;
  std::string converted(frame);
  output.swap(converted);
  return ResourcePackConversionStatus::Converted;
}
[[nodiscard]] inline ResourcePackConversionStatus
ConvertP2168ResourcePackChunkRequestFrameToP2225(std::string_view frame,
                                                 std::string& output) {
  // Keep the shared conservative three-byte allowance for the frame header.
  if (frame.size() > kResourcePackBodyBudget)
    return ResourcePackConversionStatus::CapacityExceeded;
  detail::ResourcePackCursor cursor(frame);
  auto header = cursor.var32();
  if (!cursor.valid() || header > 0x3fffU || (header & 0x3ffU) != 84)
    return ResourcePackConversionStatus::InvalidBody;
  auto body = frame.substr(cursor.offset());
  if (body.size() > kResourcePackBodyBudget - 3)
    return ResourcePackConversionStatus::CapacityExceeded;
  if (!ReadResourcePackChunkRequest(body))
    return ResourcePackConversionStatus::InvalidBody;
  std::string converted(frame);
  output.swap(converted);
  return ResourcePackConversionStatus::Converted;
}
}  // namespace magicstar::packet_adapters
#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_RESOURCE_PACKS_H_
