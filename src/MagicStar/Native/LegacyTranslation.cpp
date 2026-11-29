#include "MagicStar/Native/LegacyTranslation.h"

#include "MagicStar/PacketAdapters/P2225/P2225SubChunkBody.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/packet/SubChunkPacket.h"
#include "mc/network/packet/cerealize/core/SerializationMode.h"

#include <cstring>

namespace magicstar::native {
namespace {

using namespace packet_adapters::detail;
using Payload = SubChunkPacketPayload;
using HeightMap = Payload::HeightMapDataType;
constexpr auto kSubChunkId = MinecraftPacketIds::SubChunkPacket;
std::atomic<const void*> verifiedSubChunkVtable{nullptr};

// The pinned ABI is verified before this probe. Only packets from the same
// concrete native vtable may use the SDK payload fields in the send hook.
const void* packetVtable(const Packet& packet) noexcept {
    const void* vtable;
    std::memcpy(&vtable, static_cast<const void*>(&packet), sizeof(vtable));
    return vtable;
}

bool writeLookupBody(const SubChunkPacket& packet, std::string& body) {
    if (packet.mSerializationMode != SerializationMode::CerealOnly || packet.mCacheEnabled) return false;
    const auto& source = packet.mSubChunkData.get();
    if (source.empty() || source.size() > kSubChunkLookupEntries) return false;
    const auto mapView = [](HeightMap type, const auto& rows) -> P2225SubChunkStorage::HeightMap {
        static_assert(sizeof(Payload::HeightMapArray) == 256);
        return {static_cast<std::uint8_t>(type),
                rows ? std::string_view(reinterpret_cast<const char*>(&*rows), sizeof(*rows)) : std::string_view{}};
    };
    std::array<P2225SubChunkStorage, kSubChunkLookupEntries> entries;
    for (std::size_t index = 0; index < source.size(); ++index) {
        const auto& entry = source[index];
        const auto& terrain = entry.mSerializedSubChunk.get();
        if (entry.mResult != Payload::SubChunkRequestResult::Success || !terrain || entry.mBlobId.get()) return false;
        const auto& offset = entry.mSubChunkPosOffset.get();
        const auto& maps = entry.mHeightMapData.get();
        entries[index] = {{offset.mX, offset.mY, offset.mZ}, *terrain, {
            mapView(maps.mHeightMapType, maps.mSubchunkHeightMap.get()),
            mapView(maps.mRenderHeightMapType, maps.mSubchunkRenderHeightMap.get())}};
    }
    const auto& center = packet.mCenterPos.get();
    return WriteP2225SubChunkLookupBody(packet.mDimensionType.get(), {center.x, center.y, center.z},
                                       std::span(entries).first(source.size()), body);
}

} // namespace

bool verifyNativeSubChunkLookup() noexcept {
    verifiedSubChunkVtable.store(nullptr, std::memory_order_relaxed);
    try {
        const auto native = MinecraftPackets::createPacket(kSubChunkId);
        if (!native || native->getId() != kSubChunkId) return false;
        auto& packet = static_cast<SubChunkPacket&>(*native);
        packet.mCacheEnabled = false;
        packet.mDimensionType = DimensionType{-7};
        packet.mCenterPos = SubChunkPos{-177, -3, 8632};
        auto& entries = packet.mSubChunkData.get();
        for (unsigned type = 0; type <= 4; ++type) {
            auto& entry = entries.emplace_back();
            entry.mSubChunkPosOffset->mX = static_cast<schar>(type + 8);
            entry.mSubChunkPosOffset->mY = static_cast<schar>(2 - static_cast<int>(type));
            entry.mSubChunkPosOffset->mZ = static_cast<schar>(-11);
            entry.mResult = Payload::SubChunkRequestResult::Success;
            entry.mSerializedSubChunk = std::string(type == 1 ? 9000 : 7, static_cast<char>(0x40 + type));
            entry.mBlobId.get().reset();
            auto& maps = entry.mHeightMapData.get();
            maps.mHeightMapType = static_cast<HeightMap>(type);
            maps.mRenderHeightMapType = static_cast<HeightMap>(4 - type);
            maps.mSubchunkHeightMap.get().reset();
            maps.mSubchunkRenderHeightMap.get().reset();
            if (type == 1 || type == 3) {
                auto& rows = (type == 1 ? maps.mSubchunkHeightMap : maps.mSubchunkRenderHeightMap).get().emplace();
                for (unsigned r = 0; r < rows.size(); ++r)
                    for (unsigned c = 0; c < rows[r].size(); ++c)
                        rows[r][c] = static_cast<schar>(static_cast<int>(r * 16 + c) - 128);
            }
        }
        BinaryStream expected;
        packet.write(expected);
        std::string actual;
        if (!writeLookupBody(packet, actual) || actual != expected.mBuffer) return false;
        verifiedSubChunkVtable.store(packetVtable(packet), std::memory_order_release);
        return true;
    } catch (...) {
        return false;
    }
}

TranslationCacheAccess::Body findNativeSubChunkTranslation(
    TranslationCache& cache, int protocol, const Packet& packet, BinaryStream& scratch
) noexcept {
    const auto* vtable = verifiedSubChunkVtable.load(std::memory_order_acquire);
    if (!vtable || packetVtable(packet) != vtable) return {};
    TranslationCacheAccess::Body translated;
    try {
        if (!writeLookupBody(static_cast<const SubChunkPacket&>(packet), scratch.mBuffer)) return {};
        translated = TranslationCacheAccess{&cache, protocol, static_cast<std::uint32_t>(kSubChunkId),
                                            scratch.mBuffer}.find();
    } catch (...) {
        // An optimization failure must not affect the native fallback.
    }
    // On a miss the original serializer must still write and validate the
    // packet before any bytes can be sent or remembered.
    scratch.mBuffer.clear();
    scratch.mView = scratch.mBuffer;
    return translated;
}

} // namespace magicstar::native
