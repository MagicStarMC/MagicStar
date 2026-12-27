#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225Item.h"

#include <string>

namespace magicstar::packet_adapters {

enum class P2225InventoryConversionStatus {
  Converted,
  Malformed,
  Unsupported,
  TooLarge
};
inline constexpr std::size_t kP2225InventoryBodyBudget = 8U * 1024U * 1024U;

namespace detail {
class P2225InventoryWriter {
 public:
  void append(std::string_view bytes) {
    if (too_large_) {
      return;
    }
    if (bytes.size() > kP2225InventoryBodyBudget - bytes_.size()) {
      too_large_ = true;
      return;
    }
    bytes_.append(bytes);
  }
  void zero() { append(std::string_view("\0", 1)); }
  void one() { append(std::string_view("\1", 1)); }
  void unsupported() { unsupported_ = true; }
  void var32(std::uint32_t value) {
    std::string encoded;
    wire::appendVarUInt32(encoded, value);
    append(encoded);
  }
  P2225InventoryConversionStatus finish(P2225InventoryCursor const& cursor,
                                        bool unsupported, std::string& output) {
    using Status = P2225InventoryConversionStatus;
    if (!cursor.finished()) {
      return Status::Malformed;
    }
    if (unsupported) {
      return Status::Unsupported;
    }
    return finish(output);
  }
  P2225InventoryConversionStatus finish(std::string& output) {
    using Status = P2225InventoryConversionStatus;
    if (unsupported_) {
      return Status::Unsupported;
    }
    if (too_large_) {
      return Status::TooLarge;
    }
    output.swap(bytes_);
    return Status::Converted;
  }

 private:
  std::string bytes_;
  bool too_large_ = false;
  bool unsupported_ = false;
};

} // namespace detail
} // namespace magicstar::packet_adapters
