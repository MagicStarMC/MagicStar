#ifndef MAGICSTAR_PACKETADAPTERS_P2225_BLOCK_UPDATES_H_
#define MAGICSTAR_PACKETADAPTERS_P2225_BLOCK_UPDATES_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225ChunkConversion.h"

namespace magicstar::packet_adapters {
inline constexpr std::uint32_t kUpdateBlockPacket = 21;
inline constexpr std::uint32_t kUpdateBlockSyncedPacket = 110;
inline constexpr std::uint32_t kUpdateSubChunkBlocksPacket = 172;

namespace detail {
template <class ProjectBlock>
[[nodiscard]] inline P2225ChunkConversionStatus ConvertBlockUpdate(
    std::uint32_t packet_id, std::string_view body, ProjectBlock&& project_block, std::string& output) {
  using Status = P2225ChunkConversionStatus;
  if (body.size() > kP2225ChunkBodyBudget) {
    return Status::TooLarge;
  }
  if (packet_id != kUpdateBlockPacket && packet_id != kUpdateBlockSyncedPacket &&
      packet_id != kUpdateSubChunkBlocksPacket) {
    return Status::Unsupported;
  }
  ChunkCursor cursor(body);
  std::string converted;
  std::size_t copied = 0;
  bool unavailable = false;
  bool too_large = false;
  auto block = [&] {
    for (unsigned axis = 0; axis < 3; ++axis) {
      (void)cursor.Signed32();
    }
    auto start = cursor.Offset();
    auto source = cursor.Var32();
    if (!cursor.Valid()) {
      return;
    }
    auto prefix_size = start - copied;
    if (prefix_size > kP2225ChunkBodyBudget - converted.size()) {
      too_large = true;
      return;
    }
    converted.append(body.substr(copied, start - copied));
    auto target = project_block(source);
    if (!target) {
      unavailable = true;
    }
    std::string encoded;
    wire::appendVarUInt32(encoded, target.value_or(0));
    if (encoded.size() > kP2225ChunkBodyBudget - converted.size()) {
      too_large = true;
      return;
    }
    converted.append(encoded);
    copied = cursor.Offset();
  };
  if (packet_id == kUpdateSubChunkBlocksPacket) {
    for (unsigned axis = 0; axis < 3; ++axis) {
      (void)cursor.Signed32();
    }
    for (unsigned layer = 0; layer < 2; ++layer) {
      auto count = cursor.Var32();
      if (!cursor.Valid() || count > cursor.Remaining() / 7) {
        return Status::Malformed;
      }
      for (std::uint32_t index = 0; index < count; ++index) {
        block();
        if (too_large) {
          return Status::TooLarge;
        }
        (void)cursor.Var32();
        (void)cursor.Var64();
        (void)cursor.Var32();
        if (!cursor.Valid()) {
          return Status::Malformed;
        }
        if (converted.size() > kP2225ChunkBodyBudget) {
          return Status::TooLarge;
        }
      }
    }
  } else {
    block();
    if (too_large) {
      return Status::TooLarge;
    }
    (void)cursor.Var32();
    (void)cursor.Var32();
    if (packet_id == kUpdateBlockSyncedPacket) {
      (void)cursor.Var64();
      (void)cursor.Var64();
    }
  }
  if (!cursor.Finished()) {
    return Status::Malformed;
  }
  if (unavailable) {
    return Status::Unsupported;
  }
  auto tail = body.substr(copied);
  if (converted.size() > kP2225ChunkBodyBudget ||
      tail.size() > kP2225ChunkBodyBudget - converted.size()) {
    return Status::TooLarge;
  }
  converted.append(tail);
  output.swap(converted);
  return Status::Converted;
}

template <class Target>
[[nodiscard]] inline P2225ChunkConversionStatus ConvertBlockUpdate(
    std::uint32_t packet_id, std::string_view body, std::string& output) {
  return ConvertBlockUpdate(packet_id, body, Target::Project, output);
}

}  // namespace detail

[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP1001(
    std::uint32_t packet_id, std::string_view body, std::string& output) {
  return detail::ConvertBlockUpdate<detail::P1001ChunkTarget>(packet_id, body,
                                                              output);
}
[[nodiscard]] inline P2225ChunkConversionStatus ConvertP2225BlockUpdateToP2168(
    std::uint32_t packet_id, std::string_view body, std::string& output) {
  return detail::ConvertBlockUpdate<detail::P2168ChunkTarget>(packet_id, body,
                                                              output);
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKETADAPTERS_P2225_BLOCK_UPDATES_H_
