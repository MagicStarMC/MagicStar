#pragma once

#include "MagicStar/PacketAdapters/Preview/PreviewInventoryModel.h"
#include "MagicStar/PacketAdapters/Preview/PreviewPlayerMovement.h"
#include "MagicStar/PacketAdapters/P2225/P2225InventoryTransactionReader.h"
#include "MagicStar/PacketAdapters/P2259/P2259BlockItems.h"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace magicstar::packet_adapters::preview_ingress {

// Keep the same per-request wire budget as legacy inventory ingress.
inline constexpr std::size_t kStackRequestBodyBudget = 64 * 1024 - 3;
inline constexpr std::size_t kTransactionBodyBudget = 64 * 1024;
using preview_inventory::kFirstChangedContainer;
inline constexpr std::uint8_t kDiscPressAction = 18;
using ChangedContainers =
    std::array<bool, preview_inventory::kLastPreviewContainer - kFirstChangedContainer + 1>;

enum class StackRequestModel { Legacy2168And2193, P2225, P2259 };
enum class InventoryPacket { Transaction, PlayerAuthInput, StackRequest };

[[nodiscard]] constexpr std::size_t InventoryBodyBudget(InventoryPacket packet) {
    switch (packet) {
    case InventoryPacket::Transaction: return kTransactionBodyBudget;
    case InventoryPacket::PlayerAuthInput: return kPlayerAuthInputFrameBudget;
    case InventoryPacket::StackRequest: return kStackRequestBodyBudget;
    }
    return 0;
}

struct StackRequestLayout {
    std::size_t request_offset = 0;
    std::size_t request_bytes = 0;
    std::uint32_t request_count = 0;
    std::uint32_t action_count = 0;
    bool has_action_18 = false;
    ChangedContainers changed_containers{};
};

struct StackSlot {
    std::uint8_t container = 0;
    std::optional<std::uint32_t> dynamic_id;
    std::uint8_t slot = 0;
    std::int32_t stack_id = 0;
};

struct GrindstoneCraft {
    std::uint32_t recipe_network_id;
    std::uint8_t crafts;
    std::int32_t repair_cost;
};

struct RecipeDescriptor {
    std::string_view wire_bytes;
    std::string_view name;
    std::optional<std::int32_t> metadata;
};

struct CraftResult {
    RecipeDescriptor descriptor;
    std::uint16_t count = 0;
    std::uint32_t block_network_id = 0;
    std::string_view user_data;
};

struct StackAction {
    std::uint32_t wire_variant = 0;
    std::uint8_t wire_selector = 0;
    std::uint8_t native_selector = 0;
    std::string_view payload;
    std::vector<StackSlot> slots;
    std::optional<GrindstoneCraft> grindstone;
    std::vector<CraftResult> results;
    std::optional<std::uint8_t> result_crafts;
};

struct StackRequest {
    std::int32_t id;
    std::vector<StackAction> actions;
};

struct TransactionLayout {
    struct BlockClaim {
        std::uint32_t id;
        std::size_t offset;
        std::size_t length;
    };
    std::size_t offset = 0;
    std::size_t bytes = 0;
    std::uint32_t variant = 0;
    std::uint32_t action_count = 0;
    std::optional<BlockClaim> block{};
    ChangedContainers changed_containers{};
};

struct InventoryInputLayout {
    StackRequestLayout requests;
    std::optional<TransactionLayout> transaction;
};

namespace implementation {

inline StackRequestModel StackModel(WireModel source) {
    return source == WireModel::P2225 ? StackRequestModel::P2225 : StackRequestModel::P2259;
}

inline std::uint8_t LastContainer(StackRequestModel source) {
    switch (source) {
    case StackRequestModel::Legacy2168And2193: return preview_inventory::kLastLegacyContainer;
    case StackRequestModel::P2225: return preview_inventory::LastSourceContainer(WireModel::P2225);
    case StackRequestModel::P2259: return preview_inventory::LastSourceContainer(WireModel::P2259);
    }
    throw std::logic_error("unknown stack wire model");
}

inline void ObserveContainer(std::uint8_t container, StackRequestModel source, ChangedContainers& changed) {
    Require(container <= LastContainer(source), "unknown slot container for source release");
    if (container >= kFirstChangedContainer) changed[container - kFirstChangedContainer] = true;
}

struct ItemBlocks {
    const char* bodyStart;
    std::vector<TransactionLayout::BlockClaim> fields;

    void Record(std::uint32_t id, std::string_view bytes) {
        if (id) fields.push_back({id, static_cast<std::size_t>(bytes.data() - bodyStart), bytes.size()});
    }
};

class StackRequestReader {
public:
    StackRequestReader(std::string_view bytes, StackRequestModel source, ItemBlocks* itemBlocks,
                       std::vector<StackRequest>* requests = nullptr)
        : cursor_(bytes), source_(source), itemBlocks_(itemBlocks), requests_(requests) {}

    StackRequestLayout ReadBatch() {
        const auto count = Count(9);
        Require(count <= 100, "a stack request batch exceeds 100 entries");
        layout_.request_offset = cursor_.offset();
        for (std::uint32_t index = 0; index < count; ++index) ReadRequest();
        Require(cursor_.finished(), "invalid stack request body end");
        layout_.request_bytes = cursor_.offset() - layout_.request_offset;
        return layout_;
    }

    StackRequestLayout ReadEmbedded(std::size_t frame_offset) {
        ReadRequest();
        layout_.request_offset = frame_offset;
        layout_.request_bytes = cursor_.offset();
        return layout_;
    }

private:
    std::uint32_t Count(std::size_t minimum_size) {
        const auto count = cursor_.var32();
        Require(cursor_.countFits(count, minimum_size), "invalid count or truncated stack request");
        return count;
    }

    void ReadRequest() {
        const auto id = cursor_.signed32();
        Require(cursor_.valid() && id < 0 && id % 2 != 0, "invalid client stack request ID");
        const auto action_count = Count(2);
        Require(action_count >= 1 && action_count <= 100, "stack request action count is outside 1..100");
        StackRequest request{id, {}};
        if (requests_) request.actions.reserve(action_count);
        for (std::uint32_t index = 0; index < action_count; ++index) {
            auto action = ReadAction();
            if (requests_) request.actions.push_back(std::move(action));
        }
        const auto filter_count = Count(1);
        for (std::uint32_t index = 0; index < filter_count; ++index) ReadString(1000);
        const auto origin_bytes = cursor_.take(4);
        Require(cursor_.valid(), "truncated filter origin");
        const auto origin = std::bit_cast<std::int32_t>(wire::little32(origin_bytes));
        Require(origin >= -1 && origin <= 15, "unknown stack request filter origin");
        ++layout_.request_count;
        layout_.action_count += action_count;
        if (requests_) requests_->push_back(std::move(request));
    }

    void ReadString(std::size_t max_bytes) {
        const auto value = cursor_.slice();
        Require(cursor_.valid() && value.size() <= max_bytes, "invalid stack request string length");
    }

    void ReadAmount() {
        const auto amount = cursor_.byte();
        Require(amount >= 1 && amount <= 64, "stack amount is outside 1..64");
    }

    std::uint8_t ReadCraftCount() {
        const auto count = cursor_.byte();
        Require(count != 0, "craft count must be nonzero");
        return count;
    }

    std::uint32_t ReadFixed32() {
        const auto bytes = cursor_.take(4);
        return cursor_.valid() ? wire::little32(bytes) : 0;
    }

    void ReadSlot(StackAction& action) {
        StackSlot slot;
        slot.container = cursor_.byte();
        Require(cursor_.valid(), "unknown slot container for source release");
        ObserveContainer(slot.container, source_, layout_.changed_containers);
        if (cursor_.boolean()) slot.dynamic_id = ReadFixed32();
        // The slot byte is followed by a fixed-width stack ID even when dynamic ID is absent.
        slot.slot = cursor_.byte();
        slot.stack_id = std::bit_cast<std::int32_t>(ReadFixed32());
        if (requests_) action.slots.push_back(slot);
    }

    RecipeDescriptor ReadItemDescriptor() {
        const auto start = cursor_.offset();
        const auto variant = cursor_.var32();
        const auto selector = cursor_.byte();
        Require(cursor_.valid() && variant <= 3 && selector == variant, "invalid stack request item descriptor");
        RecipeDescriptor descriptor;
        const auto name = variant != 0 ? cursor_.slice() : std::string_view{};
        if (variant == 1) {
            descriptor.name = name;
            descriptor.metadata = cursor_.signed32();
        }
        if (variant == 2) cursor_.take(2);
        descriptor.wire_bytes = cursor_.since(start);
        return descriptor;
    }

    void ReadIngredients() {
        const auto count = Count(4);
        for (std::uint32_t index = 0; index < count; ++index) {
            ReadItemDescriptor();
            cursor_.take(2);
            Require(cursor_.valid(), "truncated ingredient");
        }
    }

    void ReadResults(StackAction& action) {
        const auto count = Count(6);
        Require(count != 0, "a craft result list must contain an item");
        for (std::uint32_t index = 0; index < count; ++index) {
            // The native reader accepts all four descriptor kinds here. Legacy
            // item projection separately restricts which identities it can map.
            CraftResult result;
            result.descriptor = ReadItemDescriptor();
            result.count = detail::ReadP2225ItemFixed16(cursor_);
            const auto blockStart = cursor_.offset();
            result.block_network_id = cursor_.var32();
            if (itemBlocks_) itemBlocks_->Record(result.block_network_id, cursor_.since(blockStart));
            result.user_data = cursor_.slice();
            Require(cursor_.valid(), "truncated craft result");
            Require(result.count >= 1 && result.count <= 64, "craft result amount is outside 1..64");
            if (requests_) action.results.push_back(result);
        }
        action.result_crafts = ReadCraftCount();
    }

    StackAction ReadAction() {
        StackAction description;
        description.wire_variant = cursor_.var32();
        description.wire_selector = cursor_.byte();
        const auto variant = description.wire_variant;
        const auto selector = description.wire_selector;
        const auto last_variant = source_ == StackRequestModel::Legacy2168And2193 ? 17U : 18U;
        Require(cursor_.valid() && variant <= last_variant, "unknown or truncated stack action variant");
        // Selectors 7 and 8 have no variant in the published request list.
        Require(selector == (variant < 7 ? variant : variant + 2), "stack action selector disagrees with variant");
        // 2225 inserted CraftDiscPress before CraftNonImplemented and CraftResults.
        const auto action = source_ == StackRequestModel::Legacy2168And2193 && selector >= kDiscPressAction
            ? selector + 1 : selector;
        description.native_selector = static_cast<std::uint8_t>(action);
        const auto payload_start = cursor_.offset();
        switch (action) {
        case 0:
        case 1:
            ReadAmount();
            ReadSlot(description);
            ReadSlot(description);
            break;
        case 2:
            ReadSlot(description);
            ReadSlot(description);
            break;
        case 3:
            ReadAmount();
            ReadSlot(description);
            cursor_.boolean();
            break;
        case 4:
        case 5:
            ReadAmount();
            ReadSlot(description);
            break;
        case 6:
            cursor_.byte();
            break;
        case 9:
        case 19:
            break;
        case 10: {
            const auto primary = cursor_.signed32();
            const auto secondary = cursor_.signed32();
            Require(primary >= 0 && primary <= 38 && secondary >= 0 && secondary <= 38, "invalid beacon effect");
            break;
        }
        case 11:
            cursor_.signed32();
            cursor_.signed32();
            cursor_.take(4);
            break;
        case 12:
        case 13:
            cursor_.var32();
            ReadCraftCount();
            if (action == 13) ReadIngredients();
            break;
        case 14:
            Require(cursor_.var32() != 0, "creative item network ID must be nonzero");
            ReadCraftCount();
            break;
        case 15:
            cursor_.var32();
            cursor_.take(4);
            break;
        case 16: {
            const auto recipe = ReadFixed32();
            const auto crafts = ReadCraftCount();
            const auto repair_cost = cursor_.signed32();
            Require(repair_cost >= 0, "repair cost must be nonnegative");
            description.grindstone = GrindstoneCraft{recipe, crafts, repair_cost};
            break;
        }
        case 17:
            cursor_.slice();
            ReadCraftCount();
            break;
        case kDiscPressAction:
            layout_.has_action_18 = true;
            ReadString(256);
            ReadCraftCount();
            break;
        case 20:
            ReadResults(description);
            break;
        }
        Require(cursor_.valid(), "truncated or invalid stack action");
        description.payload = cursor_.since(payload_start);
        return description;
    }

    detail::P2225InventoryCursor cursor_;
    StackRequestModel source_;
    ItemBlocks* itemBlocks_;
    std::vector<StackRequest>* requests_;
    StackRequestLayout layout_;
};

struct TransactionVisitor {
    WireModel source;
    TransactionLayout layout;
    const char* bodyStart;
    ItemBlocks* itemBlocks;

    void Header(const detail::P2225TransactionHeaderView& header) {
        layout.variant = header.variant;
        if (!header.has_legacy) return;
        detail::P2225InventoryCursor slots(header.legacy_slots);
        const auto count = slots.var32();
        for (std::uint32_t index = 0; index < count; ++index) {
            ObserveContainer(slots.byte(), StackModel(source), layout.changed_containers);
            slots.slice();
        }
    }

    void Item(const P2225ItemInstanceNewView& item) {
        if (itemBlocks) itemBlocks->Record(item.block_network_id, item.block_network_id_bytes);
    }
    void Action(const detail::P2225TransactionActionView& action) {
        ++layout.action_count;
        Item(action.old_item);
        Item(action.new_item);
    }
    void UseItem(const detail::P2225TransactionUseView& use) {
        Item(use.item);
        if (use.action != 0 && use.action != 2) return;
        const auto start = use.vector_bytes.data() + use.vector_bytes.size();
        layout.block = TransactionLayout::BlockClaim{
            use.block, static_cast<std::size_t>(start - bodyStart),
            static_cast<std::size_t>(use.prediction_bytes.data() - start)};
    }
    void UseItemOnActor(const detail::P2225TransactionUseView& use) { Item(use.item); }
    void ReleaseItem(const detail::P2225TransactionUseView& use) { Item(use.item); }
};

struct ParsedInventoryInput {
    InventoryInputLayout layout;
    std::optional<P2225OrdinaryPlayerAuthInputLayout> movement;
};

inline ParsedInventoryInput ReadPlayerInventory(std::string_view body, WireModel source, ItemBlocks* itemBlocks) {
    detail::PlayerAuthInputCursor cursor(body);
    const auto movement = ReadMovementPrefix(cursor, source);
    const auto interaction = cursor.presence();
    Require(interaction.has_value() && *interaction == movement.flags[kItemInteraction],
            "item interaction presence disagrees with the movement flag");
    InventoryInputLayout inventory;
    if (*interaction) {
        const auto start = cursor.offset();
        detail::P2225InventoryCursor item(body.substr(start, kTransactionBodyBudget));
        TransactionVisitor visitor{source, {.offset = start}, body.data(), itemBlocks};
        Require(detail::ReadP2225ItemInteractionPrefix(item, visitor) == detail::P2225TransactionReadStatus::Parsed,
                "invalid or oversized embedded item interaction");
        Require(cursor.advance(item.offset()), "invalid embedded item interaction length");
        visitor.layout.bytes = item.offset();
        inventory.transaction = visitor.layout;
    }
    const auto stack = cursor.presence();
    Require(stack.has_value() && *stack == movement.flags[kItemStackRequest], "stack presence disagrees with the movement flag");
    Require(*stack || *interaction, "packet 144 has no embedded inventory operation");
    if (*stack) {
        const auto start = cursor.offset();
        StackRequestReader reader(body.substr(start, kStackRequestBodyBudget), StackModel(source), itemBlocks);
        inventory.requests = reader.ReadEmbedded(start);
        Require(cursor.advance(inventory.requests.request_bytes), "invalid embedded request length");
    }
    Require(detail::readP2225PlayerBlockActions(cursor, movement) == PlayerMovementInputStatus::Valid,
            "invalid or unsupported block actions after inventory operation");
    Require(detail::readP2225PlayerAuthInputTail(cursor), "invalid movement tail or body end after inventory operation");
    return {std::move(inventory), movement};
}

inline TransactionLayout ReadInventoryTransaction(std::string_view body, WireModel source, ItemBlocks* itemBlocks) {
    detail::P2225InventoryCursor cursor(body);
    TransactionVisitor visitor{source, {}, body.data(), itemBlocks};
    Require(detail::ReadP2225InventoryTransaction(cursor, visitor) == detail::P2225TransactionReadStatus::Parsed,
            "invalid or oversized inventory transaction");
    visitor.layout.bytes = body.size();
    return visitor.layout;
}


[[nodiscard]] inline ParsedInventoryInput ReadInventoryInput(
    std::string_view body, InventoryPacket packet, WireModel source, ItemBlocks* itemBlocks = nullptr) {
    if (body.size() > InventoryBodyBudget(packet))
        throw BodyCheck{BodyDisposition::CapacityExceeded, "inventory replay body exceeds the replay budget"};
    switch (packet) {
    case InventoryPacket::PlayerAuthInput:
        return ReadPlayerInventory(body, source, itemBlocks);
    case InventoryPacket::StackRequest: {
        const auto requests = StackRequestReader(body, StackModel(source), itemBlocks).ReadBatch();
        return {{requests, std::nullopt}, std::nullopt};
    }
    case InventoryPacket::Transaction:
        return {{StackRequestLayout{}, ReadInventoryTransaction(body, source, itemBlocks)}, std::nullopt};
    }
    throw std::logic_error("unknown inventory packet");
}

inline void RequireSharedContainers(const ChangedContainers& containers) {
    constexpr auto firstUnsupported = preview_inventory::kLastSharedContainer + 1 - kFirstChangedContainer;
    for (std::size_t index = firstUnsupported; index < containers.size(); ++index)
        RequireRepresentable(!containers[index], "slot container has no native counterpart");
}

inline std::string ProjectInventoryBlocks(
    std::string_view body, InventoryPacket packet, WireModel source,
    const ItemBlocks& items, InventoryInputLayout& inventory) {
    const auto mapBlock = source == WireModel::P2259 ? p2259::ResolveNativeBlock : p2259::ProjectExactBlock;
    std::string projected;
    projected.reserve(body.size());
    std::size_t copied = 0;
    const auto copyUntil = [&](std::size_t end) {
        projected.append(body.substr(copied, end - copied));
        copied = end;
    };
    const auto writeBlock = [&](const TransactionLayout::BlockClaim& field, std::uint32_t id) {
        copyUntil(field.offset);
        copied += field.length;
        const auto offset = projected.size();
        wire::appendVarUInt32(projected, id);
        return TransactionLayout::BlockClaim{id, offset, projected.size() - offset};
    };
    // In 144 the optional click follows transaction items, before any craft results.
    auto item = items.fields.begin();
    const auto writeItemsUntil = [&](std::size_t end) {
        for (; item != items.fields.end() && item->offset < end; ++item) {
            const auto target = mapBlock(item->id);
            RequireRepresentable(target.has_value(), "inventory item has no exact block mapping");
            if (*target != item->id) writeBlock(*item, *target);
        }
    };
    if (auto& transaction = inventory.transaction) {
        const auto end = transaction->offset + transaction->bytes;
        writeItemsUntil(end);
        if (auto& claim = transaction->block) {
            // Preserve unrecognized click claims for native validation. Item identities require an exact match.
            claim = writeBlock(*claim, mapBlock(claim->id).value_or(claim->id));
        }
        copyUntil(end);
        transaction->bytes = projected.size() - transaction->offset;
        if (transaction->bytes > kTransactionBodyBudget)
            throw BodyCheck{BodyDisposition::CapacityExceeded, "projected transaction exceeds budget"};
    }
    auto& requests = inventory.requests;
    if (requests.request_count != 0) {
        const auto end = requests.request_offset + requests.request_bytes;
        copyUntil(requests.request_offset);
        requests.request_offset = projected.size();
        writeItemsUntil(end);
        copyUntil(end);
        requests.request_bytes = projected.size() - requests.request_offset;
        if (requests.request_bytes > kStackRequestBodyBudget)
            throw BodyCheck{BodyDisposition::CapacityExceeded, "projected stack request exceeds budget"};
    }
    copyUntil(body.size());
    if (projected.size() > InventoryBodyBudget(packet))
        throw BodyCheck{BodyDisposition::CapacityExceeded, "projected inventory exceeds budget"};
    return projected;
}

} // namespace implementation

[[nodiscard]] inline BodyCheck InspectInventoryInput(
    std::string_view body, InventoryPacket packet, WireModel source, InventoryInputLayout& layout) {
    return implementation::CheckBody([&] { layout = implementation::ReadInventoryInput(body, packet, source).layout; });
}

[[nodiscard]] inline BodyCheck ProjectInventoryInput(
    std::string_view body, InventoryPacket packet, WireModel source, WireModel target,
    std::string& output, InventoryInputLayout& layout) {
    return implementation::CheckBody([&] {
        implementation::ItemBlocks items{body.data(), {}};
        auto parsed = implementation::ReadInventoryInput(body, packet, source, source != target ? &items : nullptr);
        auto& inventory = parsed.layout;
        if (source != target) {
            if (parsed.movement) implementation::RequireSharedClientMovement(*parsed.movement);
            implementation::RequireSharedContainers(inventory.requests.changed_containers);
            if (inventory.transaction)
                implementation::RequireSharedContainers(inventory.transaction->changed_containers);
        }
        auto projected = source != target && (inventory.transaction || !items.fields.empty())
            ? implementation::ProjectInventoryBlocks(body, packet, source, items, inventory)
            : std::string(body);
        output.swap(projected);
        layout = inventory;
    });
}

// Action payloads, descriptors and item data borrow the supplied body.
[[nodiscard]] inline BodyCheck DescribeStackRequests(
    std::string_view body, StackRequestModel source, std::vector<StackRequest>& output) {
    if (body.size() > kStackRequestBodyBudget)
        return {BodyDisposition::CapacityExceeded, "inventory replay body exceeds the replay budget"};
    return implementation::CheckBody([&] {
        std::vector<StackRequest> requests;
        implementation::StackRequestReader(body, source, nullptr, &requests).ReadBatch();
        output.swap(requests);
    });
}

} // namespace magicstar::packet_adapters::preview_ingress
