#pragma once

#include "MagicStar/Native/ItemRegistryAccess.h"
#include "MagicStar/PacketAdapters/P944/P944Item.h"
#include "MagicStar/PacketAdapters/P975/P975Item.h"

namespace magicstar::native {
inline std::optional<packet_adapters::ItemIdentity> ResolveBoundP944Item(
    const packet_adapters::detail::P944ItemIdentity& fact, std::uint32_t metadata) {
    auto item = ResolveNumericItem(fact.source_id, metadata);
    if (!item || item->identifier != fact.name) return std::nullopt;
    return item;
}

inline std::optional<packet_adapters::ItemIdentity> ResolveP944Item(
    const packet_adapters::P944ItemBinding& binding, std::int16_t id, std::uint32_t metadata) {
    const auto* fact = binding.FindIncoming(id);
    return fact ? ResolveBoundP944Item(*fact, metadata) : std::nullopt;
}

inline packet_adapters::P975ItemResolvers MakeP944ItemResolvers(
    std::shared_ptr<const packet_adapters::P944ItemBinding> binding) {
    if (!binding) return {};
    return {{}, [binding = std::move(binding)](std::int16_t id, std::uint32_t metadata, std::uint32_t block)
        -> std::optional<packet_adapters::P975NativeItem> {
        if (const auto* alias = packet_adapters::detail::FindP121SplitBlockItem(binding->protocol(), id, metadata, block)) {
            const auto item = ResolveNumericItem(alias->sourceId, metadata);
            if (!item || item->identifier != alias->sourceName) return std::nullopt;
            return packet_adapters::P975NativeItem{alias->sourceId, item->blockNetworkId};
        }
        const auto* fact = binding->FindIncoming(id);
        if (!fact) return std::nullopt;
        const auto item = ResolveBoundP944Item(*fact, metadata);
        if (!item) return std::nullopt;
        return packet_adapters::P975NativeItem{fact->source_id, item->blockNetworkId};
    }};
}
} // namespace magicstar::native
