#ifndef MAGICSTAR_PACKET_ADAPTERS_NETWORK_NBT_READER_H_
#define MAGICSTAR_PACKET_ADAPTERS_NETWORK_NBT_READER_H_

#include <bit>
#include <cmath>
#include <cstdint>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"

namespace magicstar::packet_adapters::detail {

// The older StartGame and actor metadata readers treat NBT floats as opaque
// bytes and leave the cursor invalid after a structural error.
inline std::uint32_t ReadLegacyNetworkNbtCount(PacketCursor& cursor) {
    auto length = cursor.signed32();
    if (length < 0) {
        cursor.invalidate();
        return 0;
    }
    return cursor.count(static_cast<std::uint32_t>(length), 1);
}

inline void ReadLegacyNetworkNbtPayload(PacketCursor& cursor, std::uint8_t type, unsigned depth) {
    // Depth is a local stack budget. All nonempty elements must also consume input bytes.
    if (!cursor.valid() || depth >= 64) {
        cursor.invalidate();
        return;
    }
    switch (type) {
    case 1: cursor.skip(1); break;
    case 2: cursor.skip(2); break;
    case 3: (void)cursor.var32(); break;
    case 4: cursor.var64(); break;
    case 5: cursor.skip(4); break;
    case 6: cursor.skip(8); break;
    case 7: cursor.skip(ReadLegacyNetworkNbtCount(cursor)); break;
    case 8: cursor.string(); break;
    case 9: {
        auto elementType = cursor.byte();
        auto length = ReadLegacyNetworkNbtCount(cursor);
        if (elementType > 12 || (elementType == 0 && length != 0)) {
            cursor.invalidate();
            break;
        }
        for (std::uint32_t index = 0; index < length && cursor.valid(); ++index) {
            ReadLegacyNetworkNbtPayload(cursor, elementType, depth + 1);
        }
        break;
    }
    case 10:
        while (cursor.valid()) {
            auto childType = cursor.byte();
            if (!cursor.valid() || childType == 0) {
                break;
            }
            cursor.string();
            ReadLegacyNetworkNbtPayload(cursor, childType, depth + 1);
        }
        break;
    case 11: {
        auto length = ReadLegacyNetworkNbtCount(cursor);
        for (std::uint32_t index = 0; index < length && cursor.valid(); ++index) {
            (void)cursor.var32();
        }
        break;
    }
    case 12: {
        auto length = ReadLegacyNetworkNbtCount(cursor);
        for (std::uint32_t index = 0; index < length && cursor.valid(); ++index) {
            cursor.var64();
        }
        break;
    }
    default: cursor.invalidate(); break;
    }
}

inline void ReadLegacyNetworkNbtCompound(PacketCursor& cursor) {
    if (cursor.byte() != 10) {
        cursor.invalidate();
        return;
    }
    cursor.string();
    ReadLegacyNetworkNbtPayload(cursor, 10, 0);
}

// Network NBT shares the cursor's canonical varints and bounds checks. Keep a
// local depth budget, and validate floating values without decoding or
// rewriting tags.
template <std::uint8_t MaxTag = 12>
[[nodiscard]] inline bool ReadNetworkNbtPayload(PacketCursor& cursor,
                                                std::uint8_t type,
                                                unsigned depth) {
  if (!cursor.valid() || depth >= 64 || type > MaxTag) {
    return false;
  }
  auto array_length = [&cursor](std::uint32_t& length) {
    auto signed_length = cursor.signed32();
    if (signed_length < 0 || !cursor.valid()) {
      return false;
    }
    length = cursor.count(static_cast<std::uint32_t>(signed_length), 1);
    return cursor.valid();
  };
  switch (type) {
    case 1:
      cursor.skip(1);
      break;
    case 2:
      cursor.skip(2);
      break;
    case 3:
      (void)cursor.var32();
      break;
    case 4:
      cursor.var64();
      break;
    case 5:
      cursor.finiteFloat();
      break;
    case 6: {
      auto low = static_cast<std::uint64_t>(cursor.little32());
      auto high = static_cast<std::uint64_t>(cursor.little32());
      if (!std::isfinite(std::bit_cast<double>(low | (high << 32)))) {
        return false;
      }
      break;
    }
    case 7: {
      std::uint32_t length = 0;
      if (!array_length(length)) {
        return false;
      }
      cursor.skip(length);
      break;
    }
    case 8:
      cursor.string();
      break;
    case 9: {
      auto element_type = cursor.byte();
      std::uint32_t length = 0;
      if (!array_length(length) || element_type > MaxTag ||
          (element_type == 0 && length != 0)) {
        return false;
      }
      for (std::uint32_t index = 0; index < length; ++index) {
        if (!ReadNetworkNbtPayload<MaxTag>(cursor, element_type, depth + 1)) {
          return false;
        }
      }
      break;
    }
    case 10:
      while (cursor.valid()) {
        auto child_type = cursor.byte();
        if (child_type == 0) {
          break;
        }
        cursor.string();
        if (!ReadNetworkNbtPayload<MaxTag>(cursor, child_type, depth + 1)) {
          return false;
        }
      }
      break;
    case 11:
    case 12: {
      std::uint32_t length = 0;
      if (!array_length(length)) {
        return false;
      }
      for (std::uint32_t index = 0; index < length && cursor.valid(); ++index) {
        if (type == 11) {
          (void)cursor.var32();
        } else {
          cursor.var64();
        }
      }
      break;
    }
    default:
      return false;
  }
  return cursor.valid();
}

template <std::uint8_t MaxTag = 12>
[[nodiscard]] inline bool ReadNetworkNbtCompound(PacketCursor& cursor) {
  if (cursor.byte() != 10) {
    return false;
  }
  cursor.string();
  return ReadNetworkNbtPayload<MaxTag>(cursor, 10, 0);
}

// Borrowed payloads keep their original depth when inspecting selected paths.
// Starting a fresh cursor must not reset the enclosing compound's depth budget.
struct NetworkNbtValueView {
  std::uint8_t type = 0;
  std::string_view payload;
  unsigned depth = 0;
};

[[nodiscard]] inline std::string_view ReadNetworkNbtString(
    PacketCursor& cursor, std::string_view body) {
  const auto length = cursor.var32();
  const auto start = cursor.offset();
  cursor.skip(length);
  return cursor.valid() ? body.substr(start, length) : std::string_view{};
}

[[nodiscard]] inline bool ReadNetworkNbtCompoundView(
    PacketCursor& cursor, std::string_view body,
    NetworkNbtValueView& output) {
  if (cursor.byte() != 10) return false;
  cursor.string();
  const auto start = cursor.offset();
  if (!ReadNetworkNbtPayload(cursor, 10, 0)) return false;
  output = {10, body.substr(start, cursor.offset() - start), 0};
  return true;
}

template <typename Visitor>
[[nodiscard]] bool VisitNetworkNbtFields(NetworkNbtValueView compound,
                                         Visitor&& visitor) {
  if (compound.type != 10 || compound.depth >= 64) return false;
  PacketCursor cursor(compound.payload);
  while (cursor.valid()) {
    const auto type = cursor.byte();
    if (type == 0) return cursor.finished();
    const auto name = ReadNetworkNbtString(cursor, compound.payload);
    const auto start = cursor.offset();
    if (!ReadNetworkNbtPayload(cursor, type, compound.depth + 1) ||
        !visitor(name, NetworkNbtValueView{type,
                                           compound.payload.substr(
                                               start, cursor.offset() - start),
                                           compound.depth + 1})) {
      return false;
    }
  }
  return false;
}

template <typename Visitor>
[[nodiscard]] bool VisitNetworkNbtList(NetworkNbtValueView list,
                                       Visitor&& visitor) {
  if (list.type != 9 || list.depth >= 64) return false;
  PacketCursor cursor(list.payload);
  const auto type = cursor.byte();
  const auto length = cursor.signed32();
  if (length < 0 || type > 12 || (type == 0 && length != 0)) return false;
  const auto count = cursor.count(static_cast<std::uint32_t>(length), 1);
  for (std::uint32_t index = 0; index < count; ++index) {
    const auto start = cursor.offset();
    if (!ReadNetworkNbtPayload(cursor, type, list.depth + 1) ||
        !visitor(NetworkNbtValueView{
            type, list.payload.substr(start, cursor.offset() - start),
            list.depth + 1})) {
      return false;
    }
  }
  return cursor.finished();
}

}  // namespace magicstar::packet_adapters::detail

#endif  // MAGICSTAR_PACKET_ADAPTERS_NETWORK_NBT_READER_H_
