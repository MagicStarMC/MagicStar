#pragma once

#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/Runtime/P120Protocol.h"
#include "MagicStar/PacketAdapters/P2225/P2225StackResponseReader.h"
#include "MagicStar/Translation/InventoryOutput.h"
#include "MagicStar/Translation/WireLayouts.h"

#include <algorithm>
#include <vector>

namespace magicstar::translation {

namespace stack_response {
using namespace packet_adapters;
using Layout = detail::StackResponseLayout;
using Read = detail::P2225StackResponseRead;

constexpr std::optional<Layout> sourceLayout(int protocol) {
    switch (protocol) {
    case 819: case 898: case 944: case 975: case 1001: return Layout::Classic;
    case 2168: return Layout::NestedOptional;
    case 2193: case 2225: return Layout::Optional;
    default: return std::nullopt;
    }
}

constexpr std::uint8_t containerLimit(int protocol) {
    if (protocol <= 686) return 62;
    if (protocol <= 924) return 63;
    return protocol >= 2225 ? 70 : 66;
}

// Each callback borrows the source span only until the complete batch is validated.
// The native server's request IDs and slot identities remain authoritative.
struct Writer {
    detail::P2225InventoryWriter& out;
    int target;
    std::uint8_t limit;
    std::vector<std::uint32_t>* requestIds{};

    Read CheckStatus(std::uint8_t status) const {
        if (status <= 67) return Read::Valid;
        return target == 2168 ? Read::Unsupported : Read::Malformed;
    }
    Read CheckContainer(std::uint8_t container) const {
        if (container > 70 && target != 2168) return Read::Malformed;
        return container <= limit ? Read::Valid : Read::Unsupported;
    }
    void BeginBatch(std::uint32_t count) const { out.var32(count); }

    void presence(bool present) const {
        if (target == 2168) out.one();
        if (present) out.one();
        else out.zero();
    }
    void Response(std::string_view header, std::optional<std::uint32_t> containers) const {
        if (requestIds) {
            std::size_t offset = 1;
            const auto id = wire::readVarUInt<std::uint32_t>(header, offset);
            if (!id || requestIds->size() >= 512) out.unsupported();
            else requestIds->push_back(*id);
        }
        const bool success = header.front() == '\0';
        if (!success && target <= 686) {
            out.one();
            out.append(header.substr(1));
        } else out.append(header);
        if (target >= 2168) {
            presence(containers.has_value());
            if (containers) out.var32(*containers);
        } else if (success) out.var32(containers.value_or(0));
        else if (containers.value_or(0)) out.unsupported();
    }

    void Container(const P2225FullContainerNameView& container, std::uint32_t slots) const {
        const auto layout = wire_layout::forProtocol(target).dynamicId;
        if (layout == wire_layout::DynamicId::None && container.dynamic_id) out.unsupported();
        out.append(layout == wire_layout::DynamicId::Optional ? container.raw_bytes : container.raw_bytes.substr(0, 1));
        // 712 always reserves four little-endian bytes, including for ordinary containers.
        if (layout == wire_layout::DynamicId::Fixed)
            out.append(container.dynamic_id ? container.raw_bytes.substr(2) : std::string_view("\0\0\0\0", 4));
        out.var32(slots);
    }

    void Slot(const detail::P2225StackResponseSlotView& slot) const {
        constexpr std::string_view empty("\0", 1);
        if (target < 776 && slot.address_and_count_bytes[0] != slot.address_and_count_bytes[1])
            out.unsupported();
        out.append(slot.address_and_count_bytes);
        if (target >= 2168) {
            presence(slot.stack_id_bytes.has_value());
            if (slot.stack_id_bytes) out.append(*slot.stack_id_bytes);
            out.append(slot.custom_name_bytes);
            if (slot.filtered_name_bytes) {
                out.one();
                out.append(*slot.filtered_name_bytes);
            } else out.zero();
        } else {
            out.append(slot.stack_id_bytes.value_or(empty));
            if (target < 766) out.append(slot.filtered_name_bytes.value_or(slot.custom_name_bytes));
            else {
                // Legacy clients interpret an empty filtered name as "show the custom name".
                if (slot.filtered_name_bytes == empty && slot.custom_name_bytes != empty) out.unsupported();
                out.append(slot.custom_name_bytes);
                out.append(slot.filtered_name_bytes.value_or(empty));
            }
        }
        out.append(slot.durability_bytes);
    }
};
} // namespace stack_response

[[nodiscard]] inline packet_adapters::P2225InventoryConversionStatus TranslateStackResponse(
    int server, int client, std::string_view body, std::string& output,
    std::vector<std::uint32_t>* requests = nullptr) {
    using namespace packet_adapters;
    using Status = P2225InventoryConversionStatus;
    using namespace stack_response;
    if (body.size() > kP2225InventoryBodyBudget) return Status::TooLarge;
    const auto source = sourceLayout(server);
    if (!source || (!sourceLayout(client) && !P121ReadinessBit(client) && !P120ReadinessBit(client) &&
                    client != 924 && client != 944 && client != 2259)) return Status::Unsupported;
    detail::P2225InventoryWriter writer;
    std::vector<std::uint32_t> observed;
    const Writer visitor{writer, client, std::min(containerLimit(client), containerLimit(server)),
                         requests ? &observed : nullptr};
    const auto status = detail::ReadStackResponse(body, *source, visitor);
    if (status == Read::Malformed) return Status::Malformed;
    if (status == Read::Unsupported) return Status::Unsupported;
    const auto result = writer.finish(output);
    if (result == Status::Converted && requests) requests->swap(observed);
    return result;
}

} // namespace magicstar::translation
