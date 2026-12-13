#include "MagicStar/Native/P2193BackendBusiness.h"

#include "MagicStar/BackendProfile.h"
#include "MagicStar/Native/ItemRegistryAccess.h"
#include "MagicStar/Native/LoadedBlockAccess.h"
#include "MagicStar/Native/OwnedBodyPacket.h"
#include "MagicStar/Native/PacketBodyDigest.h"
#include "MagicStar/PacketAdapters/P2225MovementRequests.h"
#include "MagicStar/PacketAdapters/PacketWire.h"
#include "mc/network/MinecraftPacketIds.h"

#include <array>
#include <cstddef>
#include <optional>
#include <utility>

static_assert(magicstar::backend::kProtocol == 2193, "Native business conversion requires a 2193 backend");

namespace magicstar::native {

namespace {

using packet_adapters::P2193BackendBusinessStatus;

[[nodiscard]] bool HasPreparedBusinessBody(P2193BackendBusinessStatus status) {
  return status == P2193BackendBusinessStatus::Converted ||
         status == P2193BackendBusinessStatus::VerifiedPassThrough;
}

}  // namespace

packet_adapters::P2193BackendBusinessStatus PrepareP2193NativeBusinessEgressForP2225(
    const ::Packet& source, const packet_adapters::P2193BackendBusinessPublication& publication,
    P2193PreparedNativeBusinessEgress& output) {
  const auto id = static_cast<std::uint32_t>(source.getId());
  if (packet_adapters::P2193BackendBusinessEgressRoute(id).disposition ==
      packet_adapters::P2193BackendBusinessDisposition::Reject) {
    return P2193BackendBusinessStatus::Rejected;
  }

  BinaryStream stream;
  source.write(stream);
  P2193PreparedNativeBusinessEgress prepared;
  const auto status = packet_adapters::DispatchP2193BusinessToP2225(
      id, stream.mBuffer, publication, prepared.delivery, Sha256Lowercase);
  if (!HasPreparedBusinessBody(status)) return status;

  prepared.packet = std::make_unique<OwnedBodyPacket>(source, std::string(prepared.delivery.body()));
  output = std::move(prepared);
  return status;
}

packet_adapters::P2193BackendBusinessStatus PrepareP2225NativeBusinessIngressForP2193(
    std::uint32_t id, std::string_view body, const packet_adapters::P2193BackendBusinessPublication& publication,
    std::uint64_t bound_player_runtime_id, std::string& output) {
  const auto loaded_block = [bound_player_runtime_id](const std::array<std::int32_t, 3>& coordinates)
      -> std::optional<std::uint32_t> {
    if (bound_player_runtime_id == 0) return std::nullopt;
    return ReadLoadedPlayerBlockNetworkId(bound_player_runtime_id, coordinates);
  };
  std::string prepared;
  const auto status = packet_adapters::DispatchP2225BusinessToP2193(
      id, body, publication, prepared, ResolveNumericItem, loaded_block, bound_player_runtime_id);
  if (!HasPreparedBusinessBody(status)) return status;

  if (id == static_cast<std::uint32_t>(MinecraftPacketIds::Animate)) {
    // The validated Animate prefix carries a sender ID which must match the connection's binding.
    std::size_t runtime_offset = 1;
    const auto runtime_id = packet_adapters::wire::readVarUInt<std::uint64_t>(prepared, runtime_offset);
    if (bound_player_runtime_id == 0 || runtime_id != bound_player_runtime_id) {
      return P2193BackendBusinessStatus::Rejected;
    }
  } else if (id == static_cast<std::uint32_t>(MinecraftPacketIds::PlayerAction)) {
    const auto action = packet_adapters::ReadP2225PlayerActionBody(prepared);
    if (!action || action->runtime_id != bound_player_runtime_id) {
      return P2193BackendBusinessStatus::Rejected;
    }
  }

  output.swap(prepared);
  return status;
}

}  // namespace magicstar::native
