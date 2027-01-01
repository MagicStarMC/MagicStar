#pragma once

#include "MagicStar/PacketAdapters/Common/AdapterContract.h"
#include "MagicStar/PacketAdapters/Common/PacketWire.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/Runtime/P120Protocol.h"
#include "MagicStar/Translation/WireLayouts.h"

#include <algorithm>
#include <optional>
#include <string>

namespace magicstar::translation {

using packet_adapters::PacketDirection;
inline constexpr int hosts[] = {898, 944, 975, 1001, 2168, 2193, 2225};
inline constexpr int clients26[] = {924, 944, 975, 1001, 2168, 2193, 2225, 2259};

struct Route {
    int host;
    int client;

    constexpr bool known() const {
        return (host == 819 || std::ranges::find(hosts, host) != std::end(hosts)) &&
               (P120ReadinessBit(client) || packet_adapters::P121ReadinessBit(client) ||
                std::ranges::find(clients26, client) != std::end(clients26));
    }
    constexpr bool adjacent819() const {
        return host == 819 && (client == 818 || client == 819);
    }
    constexpr bool native() const { return host == client; }
    constexpr bool embeddedItems() const {
        const auto layout = wire_layout::forProtocol(client).components;
        return layout == wire_layout::Components::Legacy120 || layout == wire_layout::Components::Legacy121;
    }
    constexpr packet_adapters::ProtocolPair direction(PacketDirection way) const {
        if (way == PacketDirection::ServerToClient) return {host, client};
        return {client, host};
    }
};

struct Frame {
    std::uint32_t id;
    std::string_view body;

    static std::optional<Frame> primary(std::string_view bytes) {
        std::size_t cursor{};
        auto header = packet_adapters::wire::readVarUInt<std::uint32_t>(bytes, cursor);
        if (!header || !*header || *header > 1023) return std::nullopt;
        return Frame{*header, bytes.substr(cursor)};
    }

    static std::string encode(std::uint32_t id, std::string_view body) {
        std::string result;
        result.reserve(body.size() + 2);
        packet_adapters::wire::appendVarUInt32(result, id);
        result.append(body);
        return result;
    }
};

enum class Action { Pass, Replace, Omit, Reply, Unsupported, Malformed };

struct Delivery {
    Action action;
    // A replacement is always a complete framed packet owned by the caller.
    std::string bytes{};

    static Delivery replace(std::uint32_t id, std::string_view body) {
        return {Action::Replace, Frame::encode(id, body)};
    }
};

} // namespace magicstar::translation
