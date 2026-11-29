#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225Actor.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace magicstar {

class MinecartIdentities {
public:
    struct Minecart {
        std::int64_t unique_id;
        packet_adapters::P2225MinecartDisplayActor display;
    };
    using Identity = std::shared_ptr<const Minecart>;

    void publish(std::int64_t unique_id, std::uint64_t runtime_id, std::string_view actor_type) {
        std::erase_if(mMinecarts, [=](const auto& actor) {
            return actor->unique_id == unique_id || actor->display.runtime_id == runtime_id;
        });
        const auto type = packet_adapters::CanonicalP2225DisplayMinecartType(actor_type);
        if (!type.empty()) {
            mMinecarts.push_back(std::make_shared<const Minecart>(
                Minecart{unique_id, {runtime_id, type}}));
        }
    }

    void remove(std::int64_t unique_id) {
        std::erase_if(mMinecarts, [unique_id](const auto& actor) { return actor->unique_id == unique_id; });
    }

    void clear() { mMinecarts.clear(); }

    [[nodiscard]] Identity find(std::uint64_t runtime_id) const {
        const auto actor = std::ranges::find_if(mMinecarts, [runtime_id](const auto& candidate) {
            return candidate->display.runtime_id == runtime_id;
        });
        return actor == mMinecarts.end() ? nullptr : *actor;
    }

    [[nodiscard]] bool contains(const Identity& expected) const {
        // A retained handle cannot match a replacement that reuses both wire IDs.
        return expected && std::ranges::find(mMinecarts, expected) != mMinecarts.end();
    }

private:
    std::vector<Identity> mMinecarts;
};

} // namespace magicstar
