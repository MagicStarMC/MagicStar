#include "MagicStar/Native/BlockRegistrySnapshot.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/PacketAdapters/Common/BlockStateNetworkHash.h"
#include "mc/deps/nbt/ByteTag.h"
#include "mc/deps/nbt/CompoundTag.h"
#include "mc/deps/nbt/CompoundTagVariant.h"
#include "mc/deps/nbt/IntTag.h"
#include "mc/deps/nbt/StringTag.h"
#include "mc/world/level/BlockPalette.h"
#include "mc/world/level/Level.h"
#include "mc/world/level/block/Block.h"
#include "mc/world/level/block/registry/BlockTypeRegistry.h"

#include <cstddef>
#include <string_view>
#include <unordered_set>

namespace magicstar::native {

[[nodiscard]] std::optional<NativeBlockRegistrySnapshot>
collectNativeBlockRegistry(Level& level, NativeBlockRegistryFailure& failure) {
    constexpr std::size_t maxBytes = 32U * 1024U * 1024U;
    constexpr std::uint32_t maxStates = 131072;
    constexpr std::size_t maxBlockTypes = 8192;
    constexpr std::size_t maxNbtBytes = 1024U * 1024U;
    auto registry = level.getBlockTypeRegistry();
    auto const& blockTypes = registry->mBlockLookupMap.get();
    failure.phase = "block_type_count";
    if (blockTypes.empty() || blockTypes.size() > maxBlockTypes) { return std::nullopt; }
    failure.phase = "palette_type";
    auto& palette = level.getBlockPalette();
    auto const paletteType = palette.getPaletteType();
    if (paletteType != BlockPalette::PaletteType::Hashed) {
        return std::nullopt;
    }

    NativeBlockRegistrySnapshot snapshot{
        static_cast<std::uint32_t>(blockTypes.size()), static_cast<int>(paletteType), {"MSBR\x01", 5}, {}
    };
    auto appendUint32 = [&](std::uint32_t value) {
        for (unsigned index = 0; index < 4; ++index) {
            snapshot.bytes.push_back(static_cast<char>((value >> (index * 8)) & 0xffU));
        }
    };
    appendUint32(static_cast<std::uint32_t>(snapshot.paletteType));
    appendUint32(snapshot.blockTypes);
    appendUint32(0);
    std::unordered_set<std::uint32_t> networkIds;
    std::unordered_set<std::uint32_t> networkHashes;
    for (auto const& entry : blockTypes) {
        auto const& blockType = entry.second;
        failure.phase = "block_type";
        if (!blockType) { return std::nullopt; }
        auto const initialStateCount = snapshot.states.size();
        bool valid = false;
        blockType->forEachBlockPermutation([&](Block const& block) {
            valid = false;
            failure.phase = "assigned_id";
            failure.states = static_cast<std::uint32_t>(snapshot.states.size());
            failure.blockType = block.getTypeName();
            failure.networkId = static_cast<std::uint32_t>(block.mNetworkId);
            if (snapshot.states.size() == maxStates || !block.mHasRuntimeId) { return false; }
            failure.phase = "state_tags";
            auto const& serialization = block.mSerializationId.get();
            auto const nameEntry = serialization.mTags.find("name");
            auto const statesEntry = serialization.mTags.find("states");
            if (nameEntry == serialization.mTags.end() || statesEntry == serialization.mTags.end()
                || !nameEntry->second.hold<StringTag>() || !statesEntry->second.hold<CompoundTag>()) {
                return false;
            }
            std::string_view const name = static_cast<std::string const&>(nameEntry->second.get<StringTag>());
            failure.phase = "state_name";
            if (name.empty() || name != block.getTypeName()) { return false; }
            failure.phase = "state_properties";
            auto const& states = statesEntry->second.get<CompoundTag>();
            if (states.size() > packet_adapters::kBlockStatePropertyBudget) { return false; }
            std::vector<packet_adapters::BlockStateHashProperty> properties;
            properties.reserve(states.size());
            for (auto const& [propertyName, property] : states.mTags) {
                switch (property.getId()) {
                case Tag::Type::Byte:
                    properties.push_back({propertyName, static_cast<std::uint8_t>(property.get<ByteTag>().data)});
                    break;
                case Tag::Type::Int:
                    properties.push_back({propertyName, static_cast<std::int32_t>(property.get<IntTag>().data)});
                    break;
                case Tag::Type::String:
                    properties.push_back({
                        propertyName,
                        std::string_view{static_cast<std::string const&>(property.get<StringTag>())}
                    });
                    break;
                default: return false;
                }
            }
            auto const hash = packet_adapters::blockStateNbtHash(name, properties);
            failure.phase = "state_hash";
            failure.canonicalHash = hash.value_or(0);
            failure.computedHash = block.computeRawSerializationIdHashForNetwork();
            failure.cachedHash = static_cast<std::uint32_t>(block.mSerializationIdHashForNetwork);
            if (!hash || *hash != failure.computedHash || *hash != failure.cachedHash) {
                return false;
            }
            auto const networkId = static_cast<std::uint32_t>(block.mNetworkId);
            // Verify that the assigned ID resolves to the same native permutation.
            failure.phase = "palette_lookup";
            if (&palette.getBlock(networkId) != &block) { return false; }
            failure.phase = "unique_network_id";
            if (!networkIds.insert(networkId).second) { return false; }
            failure.phase = "unique_network_hash";
            if (!networkHashes.insert(*hash).second) { return false; }
            failure.phase = "encoding";
            auto const nbt = serialization.toBinaryNbt();
            if (nbt.empty() || nbt.size() > maxNbtBytes || snapshot.bytes.size() > maxBytes - 12
                || nbt.size() > maxBytes - snapshot.bytes.size() - 12) {
                return false;
            }
            appendUint32(networkId);
            appendUint32(*hash);
            appendUint32(static_cast<std::uint32_t>(nbt.size()));
            snapshot.bytes.append(nbt);
            snapshot.states.push_back({networkId, *hash});
            valid = true;
            return true;
        });
        if (!valid || snapshot.states.size() == initialStateCount) { return std::nullopt; }
    }
    const auto stateCount = static_cast<std::uint32_t>(snapshot.states.size());
    for (unsigned index = 0; index < 4; ++index) {
        snapshot.bytes[13 + index] = static_cast<char>((stateCount >> (index * 8)) & 0xffU);
    }
    return snapshot;
}

} // namespace magicstar::native
#endif
