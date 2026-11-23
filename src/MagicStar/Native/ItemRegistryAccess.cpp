#include "MagicStar/Native/ItemRegistryAccess.h"

#if defined(MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD) && MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "ll/api/service/Bedrock.h"
#    include "mc/common/SharedPtr.h"
#    include "mc/deps/core/string/HashedString.h"
#    include "mc/world/item/Item.h"
#    include "mc/world/item/ItemStack.h"
#    include "mc/world/item/registry/ItemRegistryRef.h"
#    include "mc/world/level/Level.h"
#    include "mc/world/level/block/Block.h"

namespace magicstar::native {

std::optional<packet_adapters::ItemIdentity> ResolveNumericItem(
    std::int16_t itemId, std::uint32_t aux
) {
    auto level = ll::service::getLevel();
    if (!level || aux > 32767) { return std::nullopt; }
    auto definition = level->getItemRegistry().getItem(itemId).lock();
    if (!definition.get()) { return std::nullopt; }
    ItemStack item;
    item.reinit(*definition.get(), 1, static_cast<int>(aux));
    if (item.isNull() || item.getId() != itemId) { return std::nullopt; }
    return packet_adapters::ItemIdentity{
        item.getTypeName(), item.mBlock ? static_cast<std::uint32_t>(item.mBlock->mNetworkId) : 0
    };
}

std::optional<packet_adapters::ItemIdentity> ResolveNamedItem(
    std::string_view name, std::uint32_t metadata) {
  auto level = ll::service::getLevel();
  if (!level || metadata > 32767) return std::nullopt;
  auto definition = level->getItemRegistry().getItem(HashedString(name)).lock();
  if (!definition.get()) return std::nullopt;
  ItemStack item;
  item.reinit(*definition.get(), 1, static_cast<int>(metadata));
  if (item.isNull() || item.getTypeName() != name) return std::nullopt;
  return packet_adapters::ItemIdentity{
      item.getTypeName(),
      item.mBlock ? static_cast<std::uint32_t>(item.mBlock->mNetworkId) : 0};
}

} // namespace magicstar::native
#endif
