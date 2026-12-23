#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "MagicStar/PacketAdapters/P120/P671ItemIdentity.h"
#include "MagicStar/PacketAdapters/P120/P671Terrain.h"
#include "MagicStar/PacketAdapters/P120/P671NativeRegistryOrder.h"
#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"
#include "MagicStar/PacketAdapters/P2225/P2225ItemRegistry.h"

namespace magicstar::packet_adapters {

using P671InventoryStatus = P2225InventoryConversionStatus;

class P671InventoryDisplayBinding {
public:
    P671InventoryDisplayBinding(const P671InventoryDisplayBinding&) = delete;
    P671InventoryDisplayBinding& operator=(const P671InventoryDisplayBinding&) = delete;

    [[nodiscard]] std::optional<std::int16_t> targetId(std::int16_t source) const {
        const auto found = std::lower_bound(ids_.begin(), ids_.end(), source,
            [](const auto& row, auto value) { return row.source < value; });
        return found != ids_.end() && found->source == source
            ? std::optional{found->target} : std::nullopt;
    }

private:
    friend const P671InventoryDisplayBinding* BindP671VanillaInventoryDisplay(
        std::string_view, std::string_view, P671InventorySha256, P671NativeRegistryOrderPolicy);

    P671InventoryDisplayBinding() {
        ids_.reserve(detail::kP671BdsItemFacts.size());
        for (const auto& source : detail::kP2168ItemRegistryFacts) {
            // The source_id is from the captured p2225 BDS, not the p2168 target.
            const auto* target = FindP671ItemIdentity(source.name);
            if (target && source.name != "minecraft:air")
                ids_.push_back({source.source_id, target->item_id});
        }
        std::sort(ids_.begin(), ids_.end(),
            [](const auto& left, const auto& right) { return left.source < right.source; });
    }

    struct Row { std::int16_t source, target; };
    std::vector<Row> ids_;
};

// Proves only the two table identities. The caller still needs the native
// registry for this server, the exact StartGame sent for this connection
// generation, and the ordinary vanilla inventory session.
[[nodiscard]] inline const P671InventoryDisplayBinding* BindP671VanillaInventoryDisplay(
    std::string_view nativeRegistry, std::string_view embeddedRegistry, P671InventorySha256 sha256,
    P671NativeRegistryOrderPolicy policy = P671NativeRegistryOrderPolicy::ExactWindowsOnly) {
    if (embeddedRegistry.size() != detail::kP671BdsReferenceBodySize ||
        !VerifyP671NativeRegistryOrder(nativeRegistry, sha256, policy)) return nullptr;
    static const auto reference = BuildP671BdsReferenceEmbeddedItemRegistry();
    if (embeddedRegistry != reference) return nullptr;
    static const P671InventoryDisplayBinding binding;
    return &binding;
}

namespace detail {

inline constexpr std::uint32_t kP671MainInventorySize = 36;
inline constexpr std::string_view kP671PlainItemExtra("\0\0\0\0\0\0\0\0\0\0", 10);

[[nodiscard]] inline bool P671StaticMainInventory(const P2225FullContainerNameView& container) {
    // FullContainerName: CombinedHotbarAndInventory=12, Inventory=29.
    return !container.dynamic_id && (container.name == 12 || container.name == 29);
}

[[nodiscard]] inline bool P671EmptyNativeStack(const P2225ItemInstanceNewView& item) {
    return item.item_id == 0 && item.count == 0 && item.metadata == 0 &&
           !item.has_stack_network_id && item.block_network_id == 0 && item.user_data.empty();
}

inline void WriteP671DisplayZigzag(P2225InventoryWriter& writer, std::uint32_t bits) {
    writer.var32((bits << 1) ^ (0U - (bits >> 31)));
}

inline void WriteP671DisplayItem(const P2225ItemInstanceNewView& source,
                                const P671InventoryDisplayBinding& binding,
                                P2225InventoryWriter& writer) {
    if (source.item_id == 0) {
        if (P671EmptyNativeStack(source)) writer.zero(); // The 671 null stack stops at its ID.
        else writer.unsupported();
        return;
    }
    const auto id = binding.targetId(source.item_id);
    // Preserve only the directly reviewed plain default stack. In particular,
    // do not strip item NBT, auxiliary values or the last extra-data lists.
    if (!id || !source.count || source.metadata != 0 || source.user_data != kP671PlainItemExtra ||
        (source.has_stack_network_id && source.stack_network_id <= 0)) {
        writer.unsupported();
        return;
    }
    // This 671 projector requires an unchanged typed hash, not a terrain display alias.
    const auto block = source.block_network_id == 0 ? std::optional{0U}
        : ProjectP2225TerrainToP671(source.block_network_id);
    if (!block) {
        writer.unsupported();
        return;
    }
    WriteP671DisplayZigzag(writer, static_cast<std::uint32_t>(*id));
    writer.append(source.count_bytes);
    writer.append(source.metadata_bytes);
    if (source.has_stack_network_id) writer.one();
    else writer.zero();
    writer.append(source.stack_network_id_bytes);
    WriteP671DisplayZigzag(writer, *block);
    writer.append(source.user_data_bytes);
}

} // namespace detail

// Read-only, clientbound packet 49, standard main inventory. Unsupported rows
// fail the complete packet; never hide an unrepresentable real item as air.
[[nodiscard]] inline P671InventoryStatus ConvertP2225InventoryContentToP671(
    std::string_view body, std::string& output, const P671InventoryDisplayBinding* binding) {
    using Status = P671InventoryStatus;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
    detail::P2225InventoryCursor cursor(body);
    const auto window = cursor.var32();
    const auto count = cursor.var32();
    if (!cursor.countFits(count, 8)) return Status::Malformed;
    if (!binding || window != 0 || count != detail::kP671MainInventorySize)
        return Status::Unsupported;

    detail::P2225InventoryWriter writer;
    writer.var32(window);
    writer.var32(count);
    for (std::uint32_t slot = 0; slot < count; ++slot) {
        P2225ItemInstanceNewView item;
        if (!ReadP2225ItemInstanceNew(cursor, item)) return Status::Malformed;
        detail::WriteP671DisplayItem(item, *binding, writer);
    }
    const auto container = detail::ReadP2225FullContainerName(cursor);
    P2225ItemInstanceNewView storage;
    if (!container || !ReadP2225ItemInstanceNew(cursor, storage)) return Status::Malformed;
    // Old packet 49 has no modern container or storage fields.
    return writer.finish(cursor, !detail::P671StaticMainInventory(*container) ||
                         !detail::P671EmptyNativeStack(storage), output);
}

// Read-only, clientbound packet 50, one slot of that same inventory.
[[nodiscard]] inline P671InventoryStatus ConvertP2225InventorySlotToP671(
    std::string_view body, std::string& output, const P671InventoryDisplayBinding* binding) {
    using Status = P671InventoryStatus;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
    P2225InventorySlotView view;
    if (!ReadP2225InventorySlot(body, view)) return Status::Malformed;
    detail::P2225InventoryCursor header(view.header_bytes);
    header.byte();
    const auto slot = header.var32();
    const auto items = view.items();
    if (!binding || view.window_id != 0 || slot >= detail::kP671MainInventorySize ||
        (view.container && !detail::P671StaticMainInventory(*view.container)) ||
        (items.size() == 2 && !detail::P671EmptyNativeStack(items.front())))
        return Status::Unsupported;

    detail::P2225InventoryWriter writer;
    writer.var32(view.window_id); // 671 slot begins with VarUInt32, 2225 with a byte.
    writer.var32(slot);
    detail::WriteP671DisplayItem(items.back(), *binding, writer);
    return writer.finish(output);
}

} // namespace magicstar::packet_adapters
