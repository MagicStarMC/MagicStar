#pragma once

#include "MagicStar/PacketAdapters/P2193/P2193GearContent.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"

#include <string>
#include <vector>

namespace magicstar::packet_adapters {

struct TradeItemTarget {
    std::string_view name;
    std::string_view states{}; // Empty keeps the validated source compound.
};

[[nodiscard]] inline bool ConvertEarlyTrade(int protocol, std::string_view body, std::string& output,
                                           std::vector<std::uint32_t>* offers, auto projectItem) {
    std::uint32_t blockVersion;
    switch (protocol) {
    case 589: blockVersion = 18087969U; break;
    case 594: blockVersion = 18090528U; break;
    case 618: blockVersion = 18095666U; break;
    case 622: blockVersion = 18098179U; break;
    case 630: blockVersion = 18100737U; break;
    case 649: blockVersion = 18103297U; break;
    case 662: blockVersion = 18105860U; break;
    case 671: blockVersion = 18108419U; break;
    case 685: blockVersion = 18153475U; break;
    case 712: blockVersion = 18158598U; break;
    case 729: blockVersion = 18161159U; break;
    case 748: case 766: blockVersion = 18163713U; break;
    default: return false;
    }
    struct Change {
        std::size_t offset, length;
        std::string bytes;
    };
    std::vector<Change> changes;
    const auto replace = [&](std::string_view payload, std::string bytes) {
        changes.push_back({static_cast<std::size_t>(payload.data() - body.data()), payload.size(), std::move(bytes)});
    };
    std::string version;
    wire::appendVarUInt32(version, blockVersion << 1);
    std::vector<std::uint32_t> ids;
    if (!detail::VisitLegacyTradeItems(body, offers ? &ids : nullptr, [&](const auto& item) {
        const auto target = projectItem(item);
        if (target.name.empty()) return false;
        std::string name;
        if (target.name != item.name) {
            wire::appendVarUInt32(name, static_cast<std::uint32_t>(target.name.size()));
            name.append(target.name);
            replace(item.name_payload, name);
        }
        if (!item.block.type) return target.states.empty();
        return detail::VisitNetworkNbtFields(item.block, [&](std::string_view key, auto value) {
            if (key == "version") replace(value.payload, version);
            if (key == "name" && !name.empty()) replace(value.payload, name);
            if (key == "states" && !target.states.empty()) replace(value.payload, std::string(target.states));
            return true;
        });
    })) return false;
    // Slot order is not NBT field order. Apply only the parsed fields in a single
    // forward pass, keeping all prices, IDs and unrelated nested tags verbatim.
    std::ranges::sort(changes, {}, &Change::offset);
    std::string converted;
    converted.reserve(body.size());
    std::size_t start{};
    for (const auto& change : changes) {
        converted.append(body.substr(start, change.offset - start));
        converted.append(change.bytes);
        start = change.offset + change.length;
    }
    converted.append(body.substr(start));
    if (converted.size() > detail::kP2225UpdateTradeBudget) return false;
    if (offers) offers->swap(ids);
    output.swap(converted);
    return true;
}

[[nodiscard]] inline bool ConvertEarlyP121Trade(int protocol, std::string_view body, std::string& output,
                                               const auto& binding, auto projectBlock,
                                               std::vector<std::uint32_t>* offers = nullptr) {
    return ConvertEarlyTrade(protocol, body, output, offers, [&](const auto& item) -> TradeItemTarget {
        if (!detail::ValidateLegacyTradeItem(item, binding, projectBlock)) return {};
        return {item.name};
    });
}

} // namespace magicstar::packet_adapters
