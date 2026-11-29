#pragma once

#include "MagicStar/PacketAdapters/Preview/PreviewWireModel.h"
#include "MagicStar/PacketAdapters/P2225/P2225DataStore.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace magicstar::packet_adapters::preview_data_store {

using preview_wire::BodyCheck;
using preview_wire::BodyDisposition;
using preview_wire::WireModel;
using detail::DataStoreScalarKind;

inline constexpr std::size_t kBodyBudget = 1024 * 1024;

struct BatchLayout {
    std::uint32_t actions = 0;
    std::uint32_t updates = 0;
    std::uint32_t changes = 0;
    std::uint32_t removals = 0;
};

struct FixedUpdateLayout {
    std::size_t store_name_bytes;
    std::size_t property_name_bytes;
    std::size_t path_bytes;
    DataStoreScalarKind kind;
    std::uint32_t property_count;
    std::uint32_t path_count;
};

struct PreviewUpdateLayout {
    std::size_t variable_name_bytes;
    DataStoreScalarKind kind;
    std::uint32_t count;
};

using UpdateLayout = std::variant<FixedUpdateLayout, PreviewUpdateLayout>;

namespace implementation {

using detail::P2225InventoryCursor;

inline constexpr std::size_t kPreviewVariableNameBytes = 2000;
inline constexpr std::uint32_t kMaxBatchActions = 500;
inline constexpr BodyCheck kInputLimit{BodyDisposition::CapacityExceeded, "data store body exceeds the replay budget"};
inline constexpr BodyCheck kUnverifiedIdentity{
    BodyDisposition::CannotRepresent, "data store identity and counter mapping require native evidence"};

inline bool ReadName(P2225InventoryCursor& cursor, std::size_t maxBytes) {
    const auto name = cursor.slice();
    return !name.empty() && name.size() <= maxBytes;
}

inline bool ReadDynamicValue(P2225InventoryCursor& cursor) {
    struct Container {
        std::uint32_t remaining;
        bool has_keys;
    };
    // Use an explicit stack for nested arrays and objects from the wire.
    std::vector<Container> containers{{1, false}};
    while (!containers.empty()) {
        auto& container = containers.back();
        if (container.remaining == 0) {
            containers.pop_back();
            continue;
        }
        --container.remaining;
        if (container.has_keys) cursor.slice();
        const auto tag = cursor.take(4);
        if (!cursor.valid()) return false;
        switch (const auto type = wire::little32(tag)) {
            case 0: break;
            case 1: cursor.boolean(); break;
            case 2:
            case 3: cursor.take(8); break;
            case 4: cursor.slice(); break;
            case 5:
            case 6: {
                const auto count = cursor.var32();
                const bool hasKeys = type == 6;
                if (!cursor.countFits(count, hasKeys ? 5 : 4)) return false;
                containers.push_back({count, hasKeys});
                break;
            }
            default: return false;
        }
        if (!cursor.valid()) return false;
    }
    return true;
}

inline bool ReadFixedChange(P2225InventoryCursor& cursor) {
    return ReadName(cursor, detail::kP2225DataStoreNameBytes) &&
           ReadName(cursor, detail::kP2225DataStoreNameBytes) &&
           detail::ReadDataStoreCount(cursor) && ReadDynamicValue(cursor);
}

inline std::optional<PreviewUpdateLayout> ReadPreviewUpdate(P2225InventoryCursor& cursor) {
    // The preview field order is public. Native 2259 scalar and length encoding is pending.
    const auto name = cursor.slice();
    if (name.empty() || name.size() > kPreviewVariableNameBytes) return std::nullopt;
    const auto kind = detail::ReadDataStoreScalar(cursor, detail::kDataStoreUpdateStringBytes);
    const auto count = detail::ReadDataStoreCount(cursor);
    if (!kind || !count) return std::nullopt;
    return PreviewUpdateLayout{name.size(), *kind, *count};
}

inline bool ReadPreviewChange(P2225InventoryCursor& cursor) {
    return ReadName(cursor, kPreviewVariableNameBytes) && detail::ReadDataStoreCount(cursor) &&
           detail::ReadDataStoreScalar(cursor, kBodyBudget);
}

} // namespace implementation

[[nodiscard]] inline BodyCheck InspectBatch(std::string_view body, WireModel source, BatchLayout& layout) {
    using namespace implementation;
    if (body.size() > kBodyBudget) return kInputLimit;
    P2225InventoryCursor cursor(body);
    const auto count = cursor.var32();
    if (count > kMaxBatchActions || !cursor.countFits(count, 3))
        return {BodyDisposition::InvalidBody, "invalid data store batch count"};

    BatchLayout parsed{count};
    const bool preview = source == WireModel::P2259;
    for (std::uint32_t index = 0; index < count; ++index) {
        switch (cursor.var32()) {
            case 0:
                if (preview ? !ReadPreviewUpdate(cursor) : !detail::ReadP2225DataStoreUpdate(cursor))
                    return {BodyDisposition::InvalidBody, "invalid data store update"};
                ++parsed.updates;
                break;
            case 1:
                if (preview ? !ReadPreviewChange(cursor) : !ReadFixedChange(cursor))
                    return {BodyDisposition::InvalidBody, "invalid data store change"};
                ++parsed.changes;
                break;
            case 2:
                if (!ReadName(cursor, preview ? kPreviewVariableNameBytes : detail::kP2225DataStoreNameBytes))
                    return {BodyDisposition::InvalidBody, "invalid data store removal"};
                ++parsed.removals;
                break;
            default: return {BodyDisposition::InvalidBody, "invalid data store action"};
        }
    }
    if (!cursor.finished()) return {BodyDisposition::InvalidBody, "invalid data store batch end"};
    layout = parsed;
    return {};
}

[[nodiscard]] inline BodyCheck ProjectBatch(
    std::string_view body, WireModel source, std::string& output, BatchLayout& layout) {
    BatchLayout parsed;
    const auto check = InspectBatch(body, source, parsed);
    if (!check) return check;
    if (parsed.actions != 0) return implementation::kUnverifiedIdentity;
    output = std::string(body);
    layout = parsed;
    return {};
}

[[nodiscard]] inline BodyCheck InspectUpdate(std::string_view body, WireModel source, UpdateLayout& layout) {
    if (body.size() > kBodyBudget) return implementation::kInputLimit;
    detail::P2225InventoryCursor cursor(body);
    if (source == WireModel::P2259) {
        const auto update = implementation::ReadPreviewUpdate(cursor);
        if (!update || !cursor.finished())
            return {BodyDisposition::InvalidBody, "invalid preview data store update"};
        layout = *update;
    } else {
        const auto update = detail::ReadP2225DataStoreUpdate(cursor);
        if (!update || !cursor.finished())
            return {BodyDisposition::InvalidBody, "invalid 2225 data store update"};
        layout = FixedUpdateLayout{update->store.size(), update->property.size(), update->path.size(),
                                   update->kind, update->property_count, update->path_count};
    }
    return {};
}

[[nodiscard]] inline BodyCheck CheckUpdateProjection(std::string_view body, WireModel source) {
    UpdateLayout parsed;
    const auto check = InspectUpdate(body, source, parsed);
    return check ? implementation::kUnverifiedIdentity : check;
}

} // namespace magicstar::packet_adapters::preview_data_store
