#include "MagicStar/Native/LoadedBlockAccess.h"

#if defined(MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD) && MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "ll/api/service/Bedrock.h"
#    include "mc/legacy/ActorRuntimeID.h"
#    include "mc/world/actor/player/Player.h"
#    include "mc/world/level/BlockSource.h"
#    include "mc/world/level/Level.h"
#    include "mc/world/level/block/Block.h"

namespace magicstar {

std::optional<std::uint32_t> native::ReadLoadedPlayerBlockNetworkId(
    std::uint64_t runtimeId, const std::array<std::int32_t, 3>& coordinates) {
  auto level = ll::service::getLevel();
  if (!level) return std::nullopt;
  auto player = level->getRuntimePlayer(ActorRuntimeID{runtimeId});
  if (!player) return std::nullopt;
  auto& source = player->getDimensionBlockSource();
  const BlockPos position{coordinates[0], coordinates[1], coordinates[2]};
  if (!source.hasChunksAt(position, 0, true)) return std::nullopt;
  return static_cast<std::uint32_t>(source.getBlock(position).mNetworkId);
}

} // namespace magicstar
#endif
