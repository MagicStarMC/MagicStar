#include "MagicStar/Native/P1001BackendSendBoundary.h"

#include <utility>

#include "MagicStar/BackendProfile.h"
#include "MagicStar/Native/OwnedBodyPacket.h"
#include "mc/network/MinecraftPacketIds.h"
#include "mc/network/packet/StartGamePacket.h"

static_assert(magicstar::backend::kProtocol == 1001, "Native send boundary requires a protocol 1001 backend");

namespace magicstar::native {

static_assert(static_cast<unsigned>(MinecraftPacketIds::CraftingData) ==
              packet_adapters::p1001_backend::kCraftingData);
static_assert(static_cast<unsigned>(MinecraftPacketIds::CreativeContent) ==
              packet_adapters::p1001_backend::kCreativeContent);
static_assert(static_cast<unsigned>(MinecraftPacketIds::SetCommandsEnabled) ==
              packet_adapters::p1001_backend::kSetCommandsEnabled);
static_assert(static_cast<unsigned>(MinecraftPacketIds::AvailableCommands) ==
              packet_adapters::p1001_backend::kAvailableCommands);
static_assert(static_cast<unsigned>(MinecraftPacketIds::CommandOutput) ==
              packet_adapters::p1001_backend::kCommandOutput);
static_assert(static_cast<unsigned>(MinecraftPacketIds::AvailableActorIDList) ==
              packet_adapters::p1001_backend::kAvailableActorIdentifiers);
static_assert(static_cast<unsigned>(MinecraftPacketIds::BiomeDefinitionList) ==
              packet_adapters::p1001_backend::kBiomeDefinitionList);

packet_adapters::P1001BackendDispatchStatus SendP1001BackendPacket(
    P1001BackendSession& session,
    std::uint64_t generation,
    NetworkSystem& network,
    const NetworkIdentifier& recipient,
    const Packet& source,
    SubClientId recipient_sub_id,
    const packet_adapters::P1001ReferenceWorldAssets& assets,
    const P1001BlockProjection& project_block,
    const P1001RecipientCurrent& lock_current,
    P1001SingleSendOrigin original_send) {
  using Status = packet_adapters::P1001BackendDispatchStatus;
  if (generation == 0 || recipient_sub_id != SubClientId::PrimaryClient ||
      source.mSenderSubId != SubClientId::PrimaryClient || !project_block || !lock_current || !original_send) {
    return Status::Rejected;
  }

  P1001BackendDelivery delivery;
  auto cancel_delivery = [&] {
    if (delivery.confirmation) (void)session.cancelEgress(*delivery.confirmation);
    return Status::Rejected;
  };
  try {
    const auto packet_id = static_cast<std::uint32_t>(source.getId());
    if (!session.mayPrepareEgress(generation, packet_id) || !lock_current(network, recipient, generation))
      return Status::Rejected;
    BinaryStream canonical;
    source.write(canonical);
    auto reference = assets;
    if (packet_id == packet_adapters::p1001_backend::kStartGame) {
      const auto& start = static_cast<const StartGamePacket&>(source);
      if (!start.mBlockProperties->empty()) return Status::Unsupported;
      reference.source_start_game_checksum = start.mServerBlockTypeRegistryChecksum;
    }
    const auto status = session.prepareEgress(generation, packet_id, canonical.mBuffer, reference, project_block, delivery);
    if (status != Status::Converted) return status;

    OwnedBodyPacket translated(source, std::move(delivery.body));
    {
      const auto current = lock_current(network, recipient, generation);
      if (!current || !session.isEgressCurrent(generation, packet_id, delivery)) return cancel_delivery();
    }
    original_send(network, recipient, translated, recipient_sub_id);
    const auto current = lock_current(network, recipient, generation);
    if (!current) return cancel_delivery();
    if (delivery.confirmation && !session.confirmEgress(*delivery.confirmation)) return cancel_delivery();
    return Status::Converted;
  } catch (...) {
    return cancel_delivery();
  }
}

}  // namespace magicstar::native
