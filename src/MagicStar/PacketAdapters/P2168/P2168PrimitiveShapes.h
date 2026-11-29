#ifndef MAGICSTAR_PACKET_ADAPTERS_P2168_PRIMITIVE_SHAPES_H_
#define MAGICSTAR_PACKET_ADAPTERS_P2168_PRIMITIVE_SHAPES_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/PacketAdapters/P1001/P1001StartGameAdapter.h"

namespace magicstar::packet_adapters {

namespace detail {

[[nodiscard]] inline bool ReadPrimitiveShapeCommon(StartGameCursor& cursor) {
  cursor.var64();
  if (cursor.boolean() && cursor.byte() > 9) return false;
  // Location, scale, rotation, lifetime, render distance and packed color.
  constexpr std::size_t kOptionalFieldBytes[] = {12, 4, 12, 4, 4, 4};
  for (const auto size : kOptionalFieldBytes) {
    if (cursor.boolean()) cursor.skip(size);
  }
  if (cursor.boolean()) cursor.var32();  // Dimension ID.
  if (cursor.boolean()) cursor.var64();  // Attached actor unique ID.
  return cursor.valid();
}

}  // namespace detail

[[nodiscard]] inline bool ConvertP2225PrimitiveShapesToP2168(
    std::string_view body, std::string& output) {
  detail::StartGameCursor cursor(body);
  constexpr std::uint32_t kMaxShapeCount = 1048576;
  constexpr std::size_t kMinShapeBytes = 11;
  const auto count = cursor.var32();
  if (!cursor.valid() || count > kMaxShapeCount ||
      cursor.count(count, kMinShapeBytes) != count) {
    return false;
  }

  std::string converted;
  std::size_t copied = 0;
  for (std::uint32_t i = 0; i < count; ++i) {
    if (!detail::ReadPrimitiveShapeCommon(cursor)) return false;
    // A partial update can supply a payload independently of the shape type.
    switch (cursor.var32()) {
      case 0:
        break;
      case 1:  // Arrow endpoint, head length, head radius and segments.
        if (cursor.boolean()) cursor.skip(12);
        if (cursor.boolean()) cursor.skip(4);
        if (cursor.boolean()) cursor.skip(4);
        if (cursor.boolean()) cursor.skip(1);
        break;
      case 2: {  // Text.
        cursor.string();
        cursor.boolean();
        if (cursor.boolean()) cursor.skip(4);
        const auto gap = cursor.offset();
        cursor.skip(4);
        cursor.booleans(3);
        if (!cursor.valid()) return false;
        converted.append(body.substr(copied, gap - copied));
        copied = gap + 4;
        break;
      }
      case 3:  // Box bounds.
      case 4:  // Line endpoint.
        cursor.skip(12);
        break;
      case 5:  // Sphere and circle segments.
        cursor.skip(1);
        break;
      case 6:  // Cylinder radii, height and segments.
        cursor.skip(21);
        break;
      case 7:  // Pyramid width, optional depth and height.
        cursor.skip(4);
        if (cursor.boolean()) cursor.skip(4);
        cursor.skip(4);
        break;
      case 8:  // Ellipsoid radii and segments.
      case 9:  // Cone radii, height and segments.
        cursor.skip(13);
        break;
      default:
        return false;
    }
    if (!cursor.valid()) return false;
  }
  if (!cursor.finished()) return false;
  converted.append(body.substr(copied));
  output.swap(converted);
  return true;
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_P2168_PRIMITIVE_SHAPES_H_
