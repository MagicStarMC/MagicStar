#pragma once

#include "MagicStar/Native/ItemRegistryAccess.h"
#include "MagicStar/PacketAdapters/P944Registry.h"
#include "MagicStar/PacketAdapters/P975Item.h"

namespace magicstar::native {
inline std::optional<packet_adapters::ItemIdentity> ResolveP944Item(
    const packet_adapters::P944ItemBinding& binding, std::int16_t id, std::uint32_t metadata) {
    auto name = binding.FindName(id);
    if (!name) return std::nullopt;
    auto item = ResolveNumericItem(id, metadata);
    if (!item || item->identifier != *name) return std::nullopt;
    return item;
}

inline packet_adapters::P975ItemResolvers MakeP944ItemResolvers(
    std::shared_ptr<const packet_adapters::P944ItemBinding> binding) {
    if (!binding) return {};
    return {{}, [binding = std::move(binding)](std::int16_t id, std::uint32_t metadata)
        -> std::optional<packet_adapters::P975NativeItem> {
        const auto item = ResolveP944Item(*binding, id, metadata);
        if (!item) return std::nullopt;
        return packet_adapters::P975NativeItem{id, item->blockNetworkId};
    }};
}
} // namespace magicstar::native
