#pragma once

#include "MagicStar/Native/ItemRegistryAccess.h"
#include "MagicStar/PacketAdapters/P975/P975InventoryTransaction.h"
#include "MagicStar/PacketAdapters/P975/P975ItemBinding.h"

namespace magicstar::native {

inline std::optional<packet_adapters::ItemIdentity> ResolveP975Item(
    const packet_adapters::P975ItemBinding& binding, std::int16_t target, std::uint32_t metadata) {
    const auto source = binding.SourceId(target);
    const auto name = binding.FindTargetName(target);
    if (!source || !name) return std::nullopt;
    auto item = ResolveNumericItem(*source, metadata);
    if (!item || item->identifier != *name) return std::nullopt;
    return item;
}

inline packet_adapters::P975ItemResolvers MakeP975ItemResolvers(
    std::shared_ptr<const packet_adapters::P975ItemBinding> binding) {
    if (!binding) return {};
    return {
        [binding](std::int16_t source, std::uint32_t) -> std::optional<std::int16_t> {
            // Outbound items come from the native writer. Registry publication
            // has already matched these IDs to the fixed source definitions.
            return binding->TargetId(source);
        },
        [binding](std::int16_t target, std::uint32_t metadata, std::uint32_t)
            -> std::optional<packet_adapters::P975NativeItem> {
            const auto item = ResolveP975Item(*binding, target, metadata);
            if (!item) return std::nullopt;
            return packet_adapters::P975NativeItem{*binding->SourceId(target), item->blockNetworkId};
        }
    };
}

} // namespace magicstar::native
