#ifndef MAGICSTAR_PACKETADAPTERS_P2225_BLOCK_UPDATES_H_
#define MAGICSTAR_PACKETADAPTERS_P2225_BLOCK_UPDATES_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P2225/P2225ChunkConversion.h"
#include "MagicStar/PacketAdapters/P924/P924Wire.h"

namespace magicstar::packet_adapters {
namespace detail {

template <typename Target, typename Projector = decltype(&Target::Project)>
[[nodiscard]] inline P2225ChunkConversionStatus ConvertBlockUpdate(
    std::uint32_t packet_id, std::string_view body, std::string& output,
    Projector project = Target::Project, int source = 2225) {
  using Status = P2225ChunkConversionStatus;
  if (body.size() > kP2225ChunkBodyBudget) {
    return Status::TooLarge;
  }
  if (packet_id != 21 && packet_id != 110 && packet_id != 172) {
    return Status::Unsupported;
  }
  ChunkCursor cursor(body);
  std::string converted;
  std::size_t copied = 0;
  bool unavailable = false;
  bool too_large = false;
  // UpdateSubChunkBlocks uses the same network position for its base and both layers.
  auto position = [&] {
    (void)cursor.Signed32();
    const auto yStart = cursor.Offset();
    const auto y = source <= 924 ? std::bit_cast<std::int32_t>(cursor.Var32()) : cursor.Signed32();
    constexpr bool unsignedY = requires { Target::AppendBlockY(converted, y); };
    if ((source <= 924) != unsignedY) {
      if (cursor.Valid() && !too_large) {
        const auto prefix = body.substr(copied, yStart - copied);
        if (prefix.size() > kP2225ChunkBodyBudget - converted.size()) {
          too_large = true;
          return;
        }
        converted.append(prefix);
        if constexpr (unsignedY) Target::AppendBlockY(converted, y);
        else AppendSignedBlockY(converted, std::bit_cast<std::uint32_t>(y));
        too_large = converted.size() > kP2225ChunkBodyBudget;
        copied = cursor.Offset();
      }
    }
    (void)cursor.Signed32();
  };
  auto block = [&] {
    position();
    if (too_large) return;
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
    auto target = project(source);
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
  if (packet_id == 172) {
    position();
    if (too_large) return Status::TooLarge;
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
    if (packet_id == 110) {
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
