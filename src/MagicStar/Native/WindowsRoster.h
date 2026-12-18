#pragma once

#include "MagicStar/Native/OwnedBodyPacket.h"
#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/PacketAdapters/P2225/P2225Actor.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/packet/AddPlayerPacket.h"
#include "mc/network/packet/PlayerListPacket.h"

#include <cstdint>
#include <cstring>
#include <memory>
#include <variant>
#include <vector>

namespace magicstar::native {

// Body-only adapters can report a native ID without owning the payload fields.
// Match the factory's concrete Packet subobject on the pinned Windows ABI.
template <MinecraftPacketIds Id>
inline bool IsNativeWindowsPacket(Packet const& packet) {
    const auto table = [](Packet const& value) {
        void const* address{};
        std::memcpy(&address, static_cast<void const*>(&value), sizeof(address));
        return address;
    };
    static auto const expected = [&] {
        auto sample = MinecraftPackets::createPacket(Id);
        return sample ? table(*sample) : nullptr;
    }();
    return expected && table(packet) == expected;
}

// The 2225 writer stops before the final BuildPlatform for a UWP player.
// Repair only a complete prefix, without changing the shared broadcast.
[[nodiscard]] inline bool PrepareWindowsPlayer(Packet const& source, int protocol, std::shared_ptr<Packet>& projected) {
    using namespace packet_adapters;
    projected.reset();
    if (!IsNativeWindowsPacket<MinecraftPacketIds::AddPlayer>(source)) return true;
    const auto& actor = static_cast<AddPlayerPacket const&>(source);
    if (actor.mBuildPlatform != BuildPlatform::UwpDeprecated) return true;
    BinaryStream stream;
    actor.write(stream);
    auto& body = stream.mBuffer;
    if (body.size() > kP2225ActorDataBodyBudget - 4) return false;
    body.append(SupportsP121Uwp(protocol) ? "\x07\0\0\0" : "\x08\0\0\0", 4);
    packet_adapters::detail::P2225ActorEnvelope view;
    if (packet_adapters::detail::ReadP2225AddPlayer(body, view) != P2225ActorDataConversionStatus::Converted)
        return false;
    packet_adapters::detail::PacketCursor suffix(std::string_view(body).substr(view.passenger_end, body.size() - view.passenger_end - 4));
    if (suffix.readString() != actor.mDeviceId.get() || !suffix.finished()) return false;
    projected = std::make_shared<OwnedBodyPacket>(source, std::move(body));
    return true;
}

struct WindowsRoster {
    std::shared_ptr<Packet> projected;
    std::vector<std::uint32_t> uwp;

    // Cereal stops at UwpDeprecated. Keep the shared broadcast untouched and
    // retain indices so older recipients can restore just the original entries.
    [[nodiscard]] bool prepare(Packet const& source) {
        using Add = PlayerListPacketPayload::AddEntry;
        static_assert(int(BuildPlatform::UwpDeprecated) == 7 && int(BuildPlatform::Win32) == 8);
        projected.reset();
        uwp.clear();
        if (!IsNativeWindowsPacket<MinecraftPacketIds::PlayerList>(source)) return true;
        auto const& packet = static_cast<PlayerListPacket const&>(source);
        const auto& entries = packet.mEntries.get();
        if (entries.size() > 1000) return false;
        for (std::uint32_t i = 0; i < entries.size(); ++i) {
            const auto* add = std::get_if<Add>(&entries[i]);
            if (add && add->mBuildPlatform == BuildPlatform::UwpDeprecated) uwp.push_back(i);
        }
        if (uwp.empty()) return true;
        projected = MinecraftPackets::createPacket(MinecraftPacketIds::PlayerList);
        if (!projected || !IsNativeWindowsPacket<MinecraftPacketIds::PlayerList>(*projected)) return false;
        auto& copy = static_cast<PlayerListPacket&>(*projected);
        copy.mPriority = packet.mPriority;
        copy.mReliability = packet.mReliability;
        copy.mSenderSubId = packet.mSenderSubId;
        copy.mCompressible = packet.mCompressible;
        copy.mHandler = packet.mHandler;
        copy.setSerializationMode(packet.getSerializationMode());
        auto& target = copy.mEntries.get();
        target = std::vector<PlayerListPacketPayload::Entry>(entries);
        for (auto i : uwp) std::get<Add>(target[i]).mBuildPlatform = BuildPlatform::Win32;
        return true;
    }
};

} // namespace magicstar::native
