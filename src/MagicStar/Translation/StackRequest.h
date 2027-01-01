#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/StartGameSnapshot.h"
#include "MagicStar/Translation/Catalog.h"
#include "MagicStar/Translation/StackResponse.h"

namespace magicstar::translation {

struct StackScope {
    Exchange exchange;
    const Window& window;
    const Directory* recipes;
    const Directory* creative;
    std::vector<std::uint32_t>& requestIds;

    bool advertised(std::uint32_t id) const {
        // The crafting directory cannot authorize a disabled merchant slot.
        if (window.offers) return std::ranges::binary_search(*window.offers, id);
        return recipes && recipes->advertised(id);
    }
};

// Container and slot addresses are carried by #147 and embedded #144 requests.
// Stack IDs refer to this session, so translate the integer representation only.
class StackRequest {
    using Cursor = packet_adapters::detail::PacketCursor;
    using Writer = packet_adapters::detail::StartGameWriter;
    Route route;
    Cursor cursor;
    Writer out;
    const StackScope& scope;
    bool denied{};

    bool ingredient();
    bool resultItem();

    void stackId() {
        const auto value = route.client >= 2168 ? std::bit_cast<std::int32_t>(cursor.little32()) : cursor.signed32();
        if (route.host >= 2168) out.littleSigned32(value);
        else out.varSigned32(value);
    }

    void slot() {
        const auto container = cursor.byte();
        if (container > stack_response::containerLimit(route.client) ||
            container > stack_response::containerLimit(route.host)) cursor.invalidate();
        if (((container >= 31 && container <= 33) || (container >= 47 && container <= 49)) &&
            !scope.window.offers) denied = true;
        out.byte(container);
        std::optional<std::uint32_t> dynamic;
        const auto layout = wire_layout::forProtocol(route.client).dynamicId;
        if (layout == wire_layout::DynamicId::Fixed) {
            const auto value = cursor.little32();
            if (container == 63) dynamic = value;
            else if (value) cursor.invalidate();
        } else if (layout == wire_layout::DynamicId::Optional && cursor.boolean()) {
            dynamic = cursor.little32();
        }
        out.boolean(dynamic.has_value());
        if (dynamic) out.little32(*dynamic);
        out.byte(cursor.byte());
        stackId();
    }

    void text() {
        const auto value = cursor.readString();
        if (value.size() > 4096) cursor.invalidate();
        else out.string(value);
    }

    bool action() {
        const auto variant = route.client >= 2168 ? cursor.var32() : 0;
        auto id = cursor.byte();
        if (!cursor.valid()) return false;
        if (id == 7 || id == 8) return false;
        if (route.client >= 2168 && variant != (id > 8 ? id - 2U : id)) {
            cursor.invalidate();
            return false;
        }
        if (route.client >= 2225) {
            if (id == 18) return false;
            if (id > 18) --id;
        }
        const auto target = id >= 18 && route.host >= 2225 ? id + 1 : id;
        if (route.host >= 2168) out.varUInt32(target > 8 ? target - 2 : target);
        out.byte(static_cast<std::uint8_t>(target));
        switch (id) {
        case 0: case 1: out.byte(cursor.byte()); slot(); slot(); break;
        case 2: slot(); slot(); break;
        case 3: out.byte(cursor.byte()); slot(); out.boolean(cursor.boolean()); break;
        case 4: case 5: out.byte(cursor.byte()); slot(); break;
        case 6: out.byte(cursor.byte()); break;
        case 9: case 18: break;
        case 10: case 11:
            out.varUInt32(cursor.var32());
            out.varUInt32(cursor.var32());
            if (id == 11) stackId();
            break;
        case 12: case 14: {
            const auto item = cursor.var32();
            if (id == 12 ? !scope.advertised(item) : !scope.creative || !scope.creative->advertised(item))
                denied = true;
            out.varUInt32(item);
            const auto count = route.client <= 686 ? 1 : cursor.byte();
            if (!count) return false;
            out.byte(static_cast<std::uint8_t>(count));
            break;
        }
        case 13: {
            const auto recipe = cursor.var32();
            if (scope.window.offers || !scope.recipes || !scope.recipes->advertised(recipe)) denied = true;
            out.varUInt32(recipe);
            const auto count = cursor.byte();
            if (!count || (route.client > 686 && route.client <= 1001 && count != cursor.byte())) return false;
            out.byte(count);
            if (route.host <= 1001) out.byte(count);
            const auto size = cursor.count(cursor.var32(), 2);
            if (size > 512) return false;
            out.varUInt32(size);
            for (std::uint32_t i = 0; i < size; ++i) if (!ingredient()) return false;
            break;
        }
        case 15:
            out.varUInt32(cursor.var32());
            if ((route.client == 712 || route.client == 729) && cursor.byte() != 1) return false;
            out.little32(cursor.little32());
            break;
        case 16: {
            const auto recipe = route.client >= 2168 ? cursor.little32() : cursor.var32();
            if (route.host >= 2168) out.little32(recipe);
            else out.varUInt32(recipe);
            out.byte(route.client <= 686 ? 1 : cursor.byte());
            out.varUInt32(cursor.var32());
            break;
        }
        case 17:
            text();
            out.byte(route.client < 766 ? 1 : cursor.byte());
            break;
        case 19: {
            const auto size = cursor.count(cursor.var32(), 1);
            if (!size || size > 512) return false;
            out.varUInt32(size);
            for (std::uint32_t i = 0; i < size; ++i) if (!resultItem()) return false;
            out.byte(cursor.byte());
            break;
        }
        default: return false;
        }
        return cursor.valid();
    }

    Action request(std::uint32_t& remaining) {
        const auto id = cursor.var32();
        if (!cursor.valid() || !id || std::ranges::find(scope.requestIds, id) != scope.requestIds.end())
            return Action::Malformed;
        scope.requestIds.push_back(id);
        out.varUInt32(id);
        const auto count = cursor.count(cursor.var32(), 1);
        if (!count || count > remaining) return Action::Malformed;
        out.varUInt32(count);
        remaining -= count;
        for (std::uint32_t j = 0; j < count; ++j)
            if (!action()) return cursor.valid() ? Action::Unsupported : Action::Malformed;
        const auto filters = cursor.count(cursor.var32(), 1);
        if (filters > 128) return Action::Malformed;
        out.varUInt32(filters);
        for (std::uint32_t j = 0; j < filters && cursor.valid(); ++j) text();
        out.little32(cursor.little32());
        return cursor.valid() && out.bytes.size() <= 65533 ? Action::Replace : Action::Malformed;
    }

public:
    StackRequest(Route selected, std::string_view bytes, const StackScope& context)
        : route(selected), cursor(bytes), scope(context) {}

    Action prefix(std::size_t& consumed, std::string& output) {
        if (!route.known()) return Action::Malformed;
        std::uint32_t remaining = 512;
        const auto status = request(remaining);
        if (status != Action::Replace) return status;
        if (denied) return Action::Unsupported;
        consumed = cursor.offset();
        output.swap(out.bytes);
        return Action::Replace;
    }

    Action translate(std::string& output) {
        const auto requests = cursor.count(cursor.var32(), 6);
        if (!route.known() || !requests || requests > 128) return Action::Malformed;
        out.varUInt32(requests);
        std::uint32_t remaining = 512;
        for (std::uint32_t i = 0; i < requests; ++i) {
            const auto status = request(remaining);
            if (status != Action::Replace) return status;
        }
        if (!cursor.finished()) return Action::Malformed;
        if (denied) return Action::Unsupported;
        output.swap(out.bytes);
        return Action::Replace;
    }
};

} // namespace magicstar::translation
