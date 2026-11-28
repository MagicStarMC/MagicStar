#pragma once

#include "ll/api/mod/NativeMod.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <string_view>

namespace magicstar::native {

class LegacyPacketObservation {
public:
    void note(ll::mod::NativeMod& mod, unsigned protocol, std::uint32_t id,
              std::string_view disposition) noexcept {
        if (mSeen[id].exchange(true, std::memory_order_relaxed)) return;
        try {
            mod.getLogger().info("MagicStar legacy_packet protocol={} packet_id={} disposition={}",
                                 protocol, id, disposition);
        } catch (...) {}
    }

private:
    // One receipt per wire ID per call site; remote input cannot flood the log.
    std::array<std::atomic_bool, 1024> mSeen{};
};

} // namespace magicstar::native
