#pragma once

#include "MagicStar/Translation/StackResponse.h"

#include <deque>
#include <span>
#include <unordered_map>

namespace magicstar::translation {

// IDs stay in their wire zigzag representation, including client-created
// negative IDs. No inference about recipe acceptance or slot counts is made.
class RequestLedger {
    static constexpr std::size_t capacity = 512;
    std::unordered_map<std::uint32_t, std::uint8_t> pending;
    std::deque<std::uint32_t> recent;

    void retire(std::uint32_t id) {
        if (recent.size() == capacity) recent.pop_front();
        recent.push_back(id);
    }

public:
    bool submit(std::span<const std::uint32_t> ids, std::uint8_t window) {
        if (ids.size() > capacity - pending.size()) return false;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto id = ids[i];
            if (!id || pending.contains(id) || std::ranges::find(recent, id) != recent.end() ||
                std::ranges::find(ids.first(i), id) != ids.begin() + i) return false;
        }
        for (auto id : ids) pending.emplace(id, window);
        return true;
    }

    bool matches(std::span<const std::uint32_t> ids) const {
        if (ids.empty() || ids.size() > pending.size()) return false;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            if (!pending.contains(ids[i]) || std::ranges::find(ids.first(i), ids[i]) != ids.begin() + i)
                return false;
        }
        return true;
    }

    void sent(std::span<const std::uint32_t> ids) {
        for (auto id : ids) {
            if (pending.erase(id)) retire(id);
        }
    }

    void close(std::uint8_t window) {
        if (!window) return;
        for (auto it = pending.begin(); it != pending.end();) {
            if (it->second == window) {
                retire(it->first);
                it = pending.erase(it);
            } else ++it;
        }
    }
};

inline Action rejectRequests(int client, std::span<const std::uint32_t> ids, std::string& frame) {
    if (ids.empty() || ids.size() > 128) return Action::Malformed;
    packet_adapters::detail::P2225InventoryWriter out;
    const stack_response::Writer writer{out, client, stack_response::containerLimit(client)};
    writer.BeginBatch(static_cast<std::uint32_t>(ids.size()));
    for (auto id : ids) {
        std::string response(1, 1);
        packet_adapters::wire::appendVarUInt32(response, id);
        writer.Response(response, std::nullopt);
    }
    std::string body;
    if (out.finish(body) != packet_adapters::P2225InventoryConversionStatus::Converted) return Action::Malformed;
    frame = Frame::encode(148, body);
    return Action::Reply;
}

} // namespace magicstar::translation
