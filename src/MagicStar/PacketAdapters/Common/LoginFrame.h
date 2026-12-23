#ifndef MAGICSTAR_PACKET_ADAPTERS_LOGIN_FRAME_H_
#define MAGICSTAR_PACKET_ADAPTERS_LOGIN_FRAME_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/Runtime/P120Protocol.h"

namespace magicstar::packet_adapters {

enum class LoginFrameStatus { Unrelated, Ready, Invalid, CapacityExceeded };

struct LoginPrefix {
  LoginFrameStatus status;
  std::size_t protocol_offset = 0;
};

// Inspect only framing and the outer version. ConnectionRequest stays opaque:
// native decoding and online authentication must receive its original bytes.
[[nodiscard]] inline LoginPrefix InspectLoginPrefix(
    std::string_view frame, std::uint32_t expected_protocol) {
  std::size_t offset = 0;
  auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
  if (!header || *header > 0x3fffU || (*header & 0x3ffU) == 0) {
    return {LoginFrameStatus::Invalid};
  }
  if ((*header & 0x3ffU) != 1) {
    return {LoginFrameStatus::Unrelated};
  }
  if (frame.size() > 1024U * 1024U) {
    return {LoginFrameStatus::CapacityExceeded};
  }
  auto protocol_offset = offset;
  if (frame.size() - offset < 4) {
    return {LoginFrameStatus::Invalid};
  }
  std::uint32_t protocol = 0;
  for (unsigned index = 0; index < 4; ++index) {
    protocol = (protocol << 8) | static_cast<unsigned char>(frame[offset++]);
  }
  if (protocol != expected_protocol) {
    return {LoginFrameStatus::Invalid};
  }
  auto request_bytes = wire::readVarUInt<std::uint32_t>(frame, offset);
  if (!request_bytes || *request_bytes != frame.size() - offset) {
    return {LoginFrameStatus::Invalid};
  }
  if (P120ReadinessBit(expected_protocol) || IsP1219xProtocol(expected_protocol)) {
    // Both the old chain envelope and 818/819 contain two LE32-sized members.
    // Check only the boundaries. BDS owns both payloads and their validation.
    detail::PacketCursor request(frame.substr(offset));
    for (int member = 0; member < 2; ++member) {
      const auto size = request.little32();
      if (!size) return {LoginFrameStatus::Invalid};
      request.skip(size);
    }
    if (!request.finished()) return {LoginFrameStatus::Invalid};
  }
  return {LoginFrameStatus::Ready, protocol_offset};
}

// The caller owns the unchanged frame from a Ready inspection and has committed
// its route before this four-byte edit. No request copy or allocation occurs.
inline void SharedWriteLoginProtocolVersion(std::string& frame,
                                            LoginPrefix prefix,
                                            std::uint32_t native_protocol) {
  for (unsigned index = 0; index < 4; ++index) {
    frame[prefix.protocol_offset + index] =
        static_cast<char>(native_protocol >> ((3 - index) * 8));
  }
}

}  // namespace magicstar::packet_adapters

#endif  // MAGICSTAR_PACKET_ADAPTERS_LOGIN_FRAME_H_
