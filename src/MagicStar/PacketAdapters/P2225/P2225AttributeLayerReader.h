#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001/P1001AttributeLayerAdapter.h"
#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

namespace magicstar::packet_adapters::detail {

constexpr std::size_t kAttributeNameLimit = 128;
constexpr std::uint32_t kAttributeCountLimit = 1024;
constexpr std::uint32_t kAttributeLayerCountLimit = 512;

enum class AttributeOperandLayout { Fixed2225, PreviewWithString };

[[nodiscard]] inline bool ReadAttributeName(P2225InventoryCursor& cursor) {
  return cursor.slice().size() <= kAttributeNameLimit && cursor.valid();
}

[[nodiscard]] inline bool ReadAttributeLayerSettings(
    P2225InventoryCursor& cursor) {
  cursor.take(8);  // Priority and weight.
  cursor.boolean();
  cursor.boolean();
  return cursor.valid();
}

[[nodiscard]] inline bool IsAttributeOperation(std::uint32_t type,
                                                std::string_view operation) {
  if (operation == "override" || operation == "alpha_blend") return true;
  if (type == 0) {
    return operation == "and" || operation == "nand" || operation == "or" ||
           operation == "nor" || operation == "xor" || operation == "xnor";
  }
  return operation == "add" || operation == "subtract" ||
         operation == "multiply" ||
         (type == 1 && (operation == "minimum" || operation == "maximum"));
}

[[nodiscard]] inline std::optional<std::string_view> ReadEnvironmentOperand(
    P2225InventoryCursor& cursor, AttributeOperandLayout layout) {
  const auto start = cursor.offset();
  const auto type = cursor.var32();
  switch (type) {
    case 0:
      cursor.boolean();
      break;
    case 1:
      cursor.take(4);
      break;
    case 2:
      // The native wire color is four little-endian int32 channels.
      cursor.take(16);
      break;
    case 3: {
      if (layout != AttributeOperandLayout::PreviewWithString) return std::nullopt;
      constexpr std::size_t kStringAttributeValueLimit = 128;
      if (cursor.slice().size() > kStringAttributeValueLimit || cursor.slice() != "override") {
        return std::nullopt;
      }
      return cursor.since(start);
    }
    default:
      return std::nullopt;
  }
  if (!IsAttributeOperation(type, cursor.slice())) return std::nullopt;
  if (type == 1) {
    if (cursor.boolean()) cursor.take(4);
    if (cursor.boolean()) cursor.take(4);
  }
  if (!cursor.valid()) return std::nullopt;
  return cursor.since(start);
}

struct EnvironmentAttributeView {
  std::uint32_t kind;
  std::string_view name;
  std::string_view from;
  std::string_view to;
  std::string_view clock;
  std::uint32_t total = 0;
  std::uint32_t elapsed = 0;
};

[[nodiscard]] inline std::optional<EnvironmentAttributeView> ReadEnvironmentAttribute(
    P2225InventoryCursor& cursor, AttributeOperandLayout layout) {
  const auto name_start = cursor.offset();
  if (!ReadAttributeName(cursor)) return std::nullopt;
  const auto name = cursor.since(name_start);
  const auto kind = cursor.var32();
  if (kind > 2) return std::nullopt;
  const auto from = ReadEnvironmentOperand(cursor, layout);
  if (!from) return std::nullopt;
  EnvironmentAttributeView attribute{kind, name, *from, {}, {}};
  if (kind == 0) return attribute;

  const auto to = ReadEnvironmentOperand(cursor, layout);
  if (!to) return std::nullopt;
  attribute.to = *to;
  attribute.total = cursor.var32();
  attribute.elapsed = cursor.var32();
  const auto easing = cursor.signed32();
  attribute.clock = cursor.slice();
  if (!cursor.valid() || easing < 0 || easing > 31 ||
      attribute.clock.size() > kAttributeNameLimit) {
    return std::nullopt;
  }
  if (kind == 2) {
    cursor.var32();  // Local transition ticks.
    if (!ReadAttributeName(cursor) || cursor.byte() != 0) return std::nullopt;
    cursor.var32();  // Alignment threshold.
    if (!cursor.valid()) return std::nullopt;
  }
  return attribute;
}

template <typename Visit>
[[nodiscard]] inline bool ReadEnvironmentAttributes(
    P2225InventoryCursor& cursor, AttributeOperandLayout layout, Visit visit) {
  const auto count = cursor.var32();
  if (count > kAttributeCountLimit || !cursor.countFits(count, 4)) return false;
  for (std::uint32_t i = 0; i < count; ++i) {
    const auto attribute = ReadEnvironmentAttribute(cursor, layout);
    if (!attribute || !visit(*attribute)) return false;
  }
  return true;
}

enum class AttributeLayerReadError {
  None,
  CapacityExceeded,
  InvalidKind,
  InvalidLayerCount,
  InvalidLayerName,
  InvalidLayerContents,
  InvalidSettings,
  InvalidAttributes,
  InvalidRemovalCount,
  InvalidRemovalName,
  InvalidBodyEnd,
};

struct AttributeLayerReadResult {
  AttributeLayerReadError error;
  std::uint32_t kind = 0;
};

// A visitor receives each group in wire order. Views borrow the source body,
// so callers can project one group at a time without saving every attribute.
template <typename Visitor>
[[nodiscard]] inline AttributeLayerReadResult ReadAttributeLayer(
    std::string_view body, AttributeOperandLayout layout, Visitor& visitor) {
  using Error = AttributeLayerReadError;
  if (body.size() > kAttributeLayerBodyBudget) return {Error::CapacityExceeded};
  P2225InventoryCursor cursor(body);
  const auto kind = cursor.var32();
  if (!cursor.valid() || kind > 3) return {Error::InvalidKind};

  auto read_attributes = [&] {
    if (!ReadEnvironmentAttributes(cursor, layout, [&](const auto& attribute) {
          return visitor.visitAttribute(attribute);
        })) {
      return false;
    }
    visitor.endAttributes();
    return true;
  };

  if (kind == 0) {
    const auto count = cursor.var32();
    if (count > kAttributeLayerCountLimit || !cursor.countFits(count, 13)) {
      return {Error::InvalidLayerCount};
    }
    visitor.beginPacket(cursor.since(0));
    for (std::uint32_t i = 0; i < count; ++i) {
      const auto name_start = cursor.offset();
      if (!ReadAttributeName(cursor)) return {Error::InvalidLayerName};
      const auto name = cursor.since(name_start);
      const auto dimension_start = cursor.offset();
      cursor.var32();
      if (!ReadAttributeLayerSettings(cursor)) return {Error::InvalidLayerContents};
      visitor.beginAttributes(name, cursor.since(dimension_start));
      if (!read_attributes()) return {Error::InvalidLayerContents};
    }
  } else {
    if (!ReadAttributeName(cursor)) return {Error::InvalidLayerName};
    cursor.var32();

    if (kind == 1) {
      if (!ReadAttributeLayerSettings(cursor)) return {Error::InvalidSettings};
    } else if (kind == 2) {
      visitor.beginPacket(cursor.since(0));
      visitor.beginAttributes({}, {});
      if (!read_attributes()) return {Error::InvalidAttributes};
    } else {
      const auto count = cursor.var32();
      if (count > kAttributeCountLimit || !cursor.countFits(count, 1)) {
        return {Error::InvalidRemovalCount};
      }
      for (std::uint32_t i = 0; i < count; ++i) {
        if (!ReadAttributeName(cursor)) return {Error::InvalidRemovalName};
      }
    }
  }

  if (!cursor.finished()) return {Error::InvalidBodyEnd};
  return {Error::None, kind};
}

}  // namespace magicstar::packet_adapters::detail
