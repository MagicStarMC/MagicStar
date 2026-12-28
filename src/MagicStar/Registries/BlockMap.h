#pragma once

#include "MagicStar/Translation/Route.h"

namespace magicstar::translation {

class Palette;

// An ID is scoped to one verified vanilla palette. Only terrain can use a
// display alias. Interactive states must also round-trip through both ends.
class BlockMap {
public:
    explicit BlockMap(Route route);
    [[nodiscard]] std::optional<std::uint32_t> display(std::uint32_t host) const;
    [[nodiscard]] std::optional<std::uint32_t> toClient(std::uint32_t host) const;
    [[nodiscard]] std::optional<std::uint32_t> toHost(std::uint32_t client) const;
    [[nodiscard]] bool known(std::uint32_t host) const;
private:
    const Palette& host;
    const Palette& client;
};

} // namespace magicstar::translation
