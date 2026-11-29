#pragma once

#include "MagicStar/PacketAdapters/P2193/P2193Sound.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>

namespace magicstar {

template <typename Packet>
class P2193SoundOutbox {
public:
    enum class Decision { Omit, Queued, Drain, QueueFull };
    using PacketPtr = std::unique_ptr<Packet>;

    [[nodiscard]] Decision enqueue(packet_adapters::P2193SoundPacket sound, PacketPtr packet) {
        using Action = packet_adapters::P2193SoundAction;
        const bool known_handle = sound.handle && mPlayback.contains(*sound.handle);
        if ((sound.action == Action::Update || sound.action == Action::StopHandle ||
             sound.action == Action::Record) && !known_handle) return Decision::Omit;
        if (sound.action == Action::Play && sound.handle && !known_handle &&
            mPlayback.size() == kMaxTrackedSounds) return Decision::Omit;
        if (mPending.size() == kMaxPendingPackets) return Decision::QueueFull;

        // Mutating on enqueue keeps tracked handles aligned with the order in
        // which the active native send drains packets, including reentrancy.
        switch (sound.action) {
        case Action::Play:
            if (sound.handle) mPlayback.insert_or_assign(*sound.handle, std::move(sound.name));
            break;
        case Action::StopHandle:
            mPlayback.erase(*sound.handle);
            break;
        case Action::StopNamed:
            std::erase_if(mPlayback, [&](const auto& playing) { return playing.second == sound.name; });
            break;
        case Action::StopAll:
            mPlayback.clear();
            break;
        case Action::Update:
        case Action::Record:
            break;
        }
        mPending.push_back(std::move(packet));
        if (mDraining) return Decision::Queued;
        mDraining = true;
        return Decision::Drain;
    }

    [[nodiscard]] PacketPtr next() {
        if (mPending.empty()) {
            mDraining = false;
            return {};
        }
        auto packet = std::move(mPending.front());
        mPending.pop_front();
        return packet;
    }

private:
    static constexpr std::size_t kMaxTrackedSounds = 1024;
    static constexpr std::size_t kMaxPendingPackets = 64;
    std::unordered_map<std::uint64_t, std::string> mPlayback;
    std::deque<PacketPtr> mPending;
    bool mDraining = false;
};

} // namespace magicstar
