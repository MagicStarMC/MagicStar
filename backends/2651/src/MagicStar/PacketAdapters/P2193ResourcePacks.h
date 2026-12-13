#pragma once

#include <cstdint>
#include <limits>
#include <string_view>

#include "MagicStar/PacketAdapters/ResourcePackReader.h"

namespace magicstar::packet_adapters {

// Only the native sender supplies these events. Client acknowledgements never
// authenticate the connection or enable world traffic.
enum class P2193ServerSend { Challenge, LoginSuccess, Info, Stack, DataInfo, Chunk };
enum class P2193ClientAction { Reject, Forward, ForwardWithoutCache };

class P2193ResourceExchange {
  enum class Phase {
    AwaitingChallenge, AwaitingReply, AwaitingLoginSuccess, AwaitingInfo,
    AwaitingResponse, AwaitingDataInfo, Downloading, AwaitingStack,
    AwaitingStackResponse, StackResponseForwarded, Cancelled
  };

 public:
  // Native dispatch may deliver the client's reply before the send returns.
  // Arm that reply under the connection lock. A send failure closes the generation.
  bool acceptServerSend(P2193ServerSend send, std::string_view body) {
    using Send = P2193ServerSend;
    switch (send) {
      case Send::Challenge:
        if (phase_ != Phase::AwaitingChallenge) return false;
        phase_ = Phase::AwaitingReply;
        break;
      case Send::LoginSuccess:
        // BDS may use a transport that does not require a separate challenge.
        if (phase_ != Phase::AwaitingChallenge && phase_ != Phase::AwaitingLoginSuccess)
          return false;
        phase_ = Phase::AwaitingInfo;
        break;
      case Send::Info: {
        if (phase_ != Phase::AwaitingInfo) return false;
        const auto info = ReadResourcePacksInfo(body);
        if (!info) return false;
        empty_optional_offer_ = info->body.front() == '\0' && info->pack_count == 0;
        phase_ = Phase::AwaitingResponse;
        break;
      }
      case Send::Stack:
        if (phase_ != Phase::AwaitingStack || !ReadResourcePackStack(body)) return false;
        phase_ = Phase::AwaitingStackResponse;
        break;
      case Send::DataInfo:
        if ((phase_ != Phase::AwaitingDataInfo && phase_ != Phase::Downloading) ||
            !ReadResourcePackDataInfo(body)) return false;
        phase_ = Phase::Downloading;
        break;
      case Send::Chunk:
        if (phase_ != Phase::Downloading || outstanding_chunks_ == 0 ||
            !ReadResourcePackChunkData(body)) return false;
        --outstanding_chunks_;
        break;
      default: return false;
    }
    return true;
  }

  [[nodiscard]] bool resourcesOpen() const {
    return phase_ >= Phase::AwaitingInfo && phase_ <= Phase::AwaitingStackResponse;
  }

  [[nodiscard]] bool stackConfirmed() const { return phase_ == Phase::StackResponseForwarded; }

  P2193ClientAction receive(std::uint32_t header, std::string_view body) {
    using Action = P2193ClientAction;
    // Check the entire header, including both subclient fields. Cache status is
    // independent of pack sends and may follow the final stack response.
    if (header == 129 && !cache_seen_ && (resourcesOpen() || stackConfirmed()) &&
        body.size() == 1 && static_cast<std::uint8_t>(body[0]) <= 1) {
      cache_seen_ = true;
      return Action::ForwardWithoutCache;
    }
    if (header == 340 && body.empty() &&
        ((resourcesOpen() && phase_ != Phase::AwaitingInfo) || stackConfirmed())) {
      // The native pack handler owns the validation. Only response 3 confirms the stack.
      return Action::Forward;
    }
    if (header == 4 && phase_ == Phase::AwaitingReply && body.empty()) {
      phase_ = Phase::AwaitingLoginSuccess;
      return Action::Forward;
    }
    if (header == 84 && phase_ == Phase::Downloading &&
        outstanding_chunks_ < std::numeric_limits<std::uint64_t>::max() &&
        ReadResourcePackChunkRequest(body)) {
      // BDS owns pack identifiers, indices and transfer ordering. Count sends
      // without retaining client strings or restricting pipelined requests.
      ++outstanding_chunks_;
      return Action::Forward;
    }
    if (header != 8) return Action::Reject;
    auto response = ReadResourcePackResponse(body);
    if (!response) return Action::Reject;
    switch (*response) {
      case 0:
        if (!resourcesOpen() || phase_ == Phase::AwaitingInfo) return Action::Reject;
        phase_ = Phase::Cancelled;
        break;
      case 1:
        if (phase_ != Phase::AwaitingResponse) return Action::Reject;
        phase_ = Phase::AwaitingDataInfo;
        break;
      case 2:
        if ((phase_ != Phase::AwaitingResponse && phase_ != Phase::Downloading) ||
            outstanding_chunks_ != 0) return Action::Reject;
        phase_ = Phase::AwaitingStack;
        break;
      case 3:
        // Native 2193 can finish an empty optional offer directly after Info.
        if (phase_ != Phase::AwaitingStackResponse &&
            !(phase_ == Phase::AwaitingResponse && empty_optional_offer_)) return Action::Reject;
        phase_ = Phase::StackResponseForwarded;
        break;
      default: return Action::Reject;
    }
    return Action::Forward;
  }

 private:
  Phase phase_ = Phase::AwaitingChallenge;
  std::uint64_t outstanding_chunks_ = 0;
  bool cache_seen_ = false;
  bool empty_optional_offer_ = false;
};

}  // namespace magicstar::packet_adapters
