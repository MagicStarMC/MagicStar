#pragma once

#include "MagicStar/Translation/Route.h"

#include <memory>
#include <vector>

namespace magicstar::translation {

using Digest = std::optional<std::string> (*)(std::string_view);

class ItemTable;
struct PreparedItems {
    std::shared_ptr<const ItemTable> binding;
    std::string body;
};

// Only entries offered by this server and understood by this client are
// reversible. Block display aliases never participate in this table.
class ItemTable {
public:
    static PreparedItems prepare(Route route, std::string_view body, Digest digest);

    [[nodiscard]] int hostProtocol() const { return route.host; }
    [[nodiscard]] int protocol() const { return route.client; }
    [[nodiscard]] std::size_t size() const { return entries.size(); }
    [[nodiscard]] std::optional<std::int16_t> TargetId(std::int32_t hostId) const;
    [[nodiscard]] std::optional<std::int16_t> SourceId(std::int32_t clientId) const;
    [[nodiscard]] std::optional<std::int16_t> TargetIdForName(std::string_view name) const;
    [[nodiscard]] std::optional<std::string_view> FindName(std::int32_t hostId) const;
    // The canonical host name for an incoming client ID, including renamed items.
    [[nodiscard]] std::optional<std::string_view> FindTargetName(std::int32_t clientId) const;
    // The legacy client loads some definitions which have no playable host ID.
    [[nodiscard]] std::optional<std::int16_t> announcedId(std::string_view name) const;
    [[nodiscard]] bool ContainsName(std::string_view name) const;
    [[nodiscard]] bool KnowsHostId(std::int32_t id) const;

private:
    struct Entry {
        std::string_view name; // Static identity facts, never the incoming network buffer.
        std::int16_t host;
        std::int16_t client;
    };
    explicit ItemTable(Route selected) : route(selected) {}
    const Entry* fromHost(std::int32_t id) const;
    const Entry* fromClient(std::int32_t id) const;
    Route route;
    std::vector<Entry> entries;
    std::vector<std::uint16_t> byClient;
    std::vector<std::uint16_t> nameOrder;
    std::vector<std::int16_t> hostIds;
};

} // namespace magicstar::translation
