#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <span>
#include <vector>

namespace magicstar::packet_adapters {

inline constexpr std::size_t kNetworkSubChunkPayloadBudget = 8U * 1024U * 1024U;

enum class NetworkSubChunkRewriteFailure { None, MappingUnavailable, OutputBudget };
struct NetworkSubChunkRewriteDiagnostics {
    NetworkSubChunkRewriteFailure failure = NetworkSubChunkRewriteFailure::None;
    std::size_t layerIndex = 0;
    std::uint32_t paletteIndex = 0;
    std::uint32_t paletteSize = 0;
    unsigned bitsPerBlock = 0;
    std::uint32_t sourceId = 0;
    std::uint32_t referencedVoxelCount = 0;
    // Counts cover visited layers, including the entire layer containing a mapping failure.
    std::size_t repairedUnusedSlots = 0;
    std::size_t failedSlots = 0;
    std::size_t referencedFailedSlots = 0;
    std::size_t inputBytes = 0;
    // On failure this is the private prefix built so far; output itself remains untouched.
    std::size_t outputBytes = 0;
};

// Views borrow the serialized body, including any native-owned block-entity suffix after the consumed prefix.
class NetworkSubChunkView {
public:
    [[nodiscard]] static std::optional<NetworkSubChunkView> readPrefix(std::string_view payload) {
        if (payload.size() > kNetworkSubChunkPayloadBudget || payload.size() < 3 || payload[0] != 9) {
            return std::nullopt;
        }
        NetworkSubChunkView view;
        view.mPayload = payload;
        view.mLayerCount = static_cast<std::uint8_t>(payload[1]);
        if (view.mLayerCount > view.mLayers.size()) { return std::nullopt; }
        view.mAbsoluteY = std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(payload[2]));
        std::size_t offset = 3;
        for (std::size_t index = 0; index < view.mLayerCount; ++index) {
            if (offset == payload.size()) { return std::nullopt; }
            auto header = static_cast<std::uint8_t>(payload[offset++]);
            auto bits = static_cast<unsigned>(header >> 1);
            if ((header & 1U) == 0 || (bits > 6 && bits != 8 && bits != 16)) { return std::nullopt; }
            auto& layer = view.mLayers[index];
            layer.bits = bits;
            auto perWord = bits == 0 ? 0U : 32U / bits;
            auto wordBytes = bits == 0 ? 0U : ((4096U + perWord - 1) / perWord) * 4U;
            if (wordBytes > payload.size() - offset) { return std::nullopt; }
            layer.words = payload.substr(offset, wordBytes);
            offset += wordBytes;
            layer.paletteSize = 1;
            if (bits != 0) {
                auto encodedCount = wire::readVarUInt<std::uint32_t>(payload, offset);
                if (!encodedCount || (*encodedCount & 1U) != 0) { return std::nullopt; }
                layer.paletteSize = *encodedCount >> 1;
                if (layer.paletteSize == 0 || layer.paletteSize > (1U << bits)) { return std::nullopt; }
            }
            if (layer.paletteSize > payload.size() - offset) { return std::nullopt; }
            auto paletteStart = offset;
            for (std::uint32_t entry = 0; entry < layer.paletteSize; ++entry) {
                if (!wire::readVarUInt<std::uint32_t>(payload, offset)) { return std::nullopt; }
            }
            layer.palette = payload.substr(paletteStart, offset - paletteStart);
            // Every masked index fits when the palette fills the bit width.
            if (bits == 4 && layer.paletteSize < 16) {
                // Check both nibbles of eight bytes at once. Adding 16 - size
                // sets bit 4 exactly for an invalid index; no sum exceeds 30,
                // so bytes cannot carry into their neighbours. The repeated byte
                // masks work in either byte order; memcpy allows unaligned input.
                constexpr std::uint64_t low = 0x0f0f0f0f0f0f0f0fULL;
                constexpr std::uint64_t overflow = 0x1010101010101010ULL;
                const auto bias = (16U - layer.paletteSize) * 0x0101010101010101ULL;
                // 4,096 four-bit slots occupy exactly 2,048 bytes, with no padding.
                static_assert((4096 / 2) % sizeof(std::uint64_t) == 0);
                for (std::size_t i = 0; i < layer.words.size(); i += sizeof(std::uint64_t)) {
                    std::uint64_t word;
                    std::memcpy(&word, layer.words.data() + i, sizeof(word));
                    const auto even = (word & low) + bias;
                    const auto odd = ((word >> 4) & low) + bias;
                    if ((even | odd) & overflow) return std::nullopt;
                }
            } else if (bits == 8 && layer.paletteSize < 256) {
                // Each byte is a voxel, with no padding. An unsigned maximum
                // lets the compiler validate the whole layer in vector lanes.
                unsigned char largest = 0;
                for (unsigned char index : layer.words) {
                    largest = std::max(largest, index);
                }
                if (largest >= layer.paletteSize) { return std::nullopt; }
            } else if (bits != 0 && layer.paletteSize < (1U << bits)) {
                unsigned remaining = 4096;
                auto mask = (1U << bits) - 1U;
                for (std::size_t wordOffset = 0; wordOffset < layer.words.size(); wordOffset += 4) {
                    auto word = wire::little32(layer.words.substr(wordOffset, 4));
                    auto slots = std::min(perWord, remaining);
                    remaining -= slots;
                    // Trailing zero indices fit every palette; padding after the last voxel is opaque.
                    for (; word != 0 && slots != 0; word >>= bits, --slots) {
                        if ((word & mask) >= layer.paletteSize) { return std::nullopt; }
                    }
                }
            }
        }
        view.mConsumed = offset;
        return view;
    }

    [[nodiscard]] std::size_t layerCount() const { return mLayerCount; }
    [[nodiscard]] std::int8_t absoluteY() const { return mAbsoluteY; }
    [[nodiscard]] std::size_t consumedBytes() const { return mConsumed; }
    [[nodiscard]] std::optional<unsigned> bitsPerBlock(std::size_t layer) const {
        return layer < mLayerCount ? std::optional<unsigned>{mLayers[layer].bits} : std::nullopt;
    }

    // Keep palette slots even when IDs coalesce: voxel words and their padding stay native.
    // The callback returns optional<uint32_t>; missing entries must not silently retain a source ID.
    template <typename Mapping>
    [[nodiscard]] bool rewritePalettes(
        Mapping&& mapping, std::string& output, NetworkSubChunkRewriteDiagnostics* diagnostics = nullptr
    ) const {
        NetworkSubChunkRewriteDiagnostics details;
        details.inputBytes = mPayload.size();
        auto finish = [&](NetworkSubChunkRewriteFailure failure, std::size_t bytes) {
            details.failure = failure;
            details.outputBytes = bytes;
            if (diagnostics) { *diagnostics = details; }
            return failure == NetworkSubChunkRewriteFailure::None;
        };
        std::string converted;
        converted.reserve(mPayload.size());
        auto append = [&](std::string_view bytes) {
            if (bytes.size() > kNetworkSubChunkPayloadBudget - converted.size()) { return false; }
            converted.append(bytes);
            return true;
        };
        using TargetId = std::optional<std::uint32_t>;
        // Most archived terrain layers fit a four-bit palette. Larger
        // layers release their allocation before the next layer is mapped.
        std::array<TargetId, 16> localTargets;
        std::size_t copied = 0;
        for (std::size_t index = 0; index < mLayerCount; ++index) {
            auto const& layer = mLayers[index];
            details.layerIndex = index;
            details.paletteSize = layer.paletteSize;
            details.bitsPerBlock = layer.bits;
            std::vector<TargetId> largeTargets;
            std::span<TargetId> targets;
            if (layer.paletteSize <= localTargets.size()) {
                targets = {localTargets.data(), layer.paletteSize};
            } else {
                largeTargets.resize(layer.paletteSize);
                targets = largeTargets;
            }
            const auto failuresBeforeLayer = details.failedSlots;
            std::size_t offset = 0;
            for (std::uint32_t entry = 0; entry < layer.paletteSize; ++entry) {
                auto encoded = *wire::readVarUInt<std::uint32_t>(layer.palette, offset);
                auto source = (encoded >> 1) ^ (0U - (encoded & 1U));
                targets[entry] = mapping(source);
                if (!targets[entry]) { ++details.failedSlots; }
            }
            std::optional<std::uint32_t> replacement;
            // readPrefix guarantees every voxel index fits. Only missing mappings
            // need reference counts to tell unused slots from live terrain.
            if (details.failedSlots != failuresBeforeLayer) {
                const auto references = CountLayerReferences(layer);
                std::optional<std::uint32_t> firstReferencedFailure;
                for (std::uint32_t entry = 0; entry < layer.paletteSize; ++entry) {
                    if (references[entry] == 0) { continue; }
                    if (targets[entry]) {
                        if (!replacement) { replacement = targets[entry]; }
                    } else {
                        ++details.referencedFailedSlots;
                        if (!firstReferencedFailure) { firstReferencedFailure = entry; }
                    }
                }
                if (firstReferencedFailure) {
                    // Only unreachable slots may borrow a target.
                    const auto entry = *firstReferencedFailure;
                    std::size_t sourceOffset = 0;
                    std::uint32_t encoded = 0;
                    for (std::uint32_t slot = 0; slot <= entry; ++slot) {
                        encoded = *wire::readVarUInt<std::uint32_t>(layer.palette, sourceOffset);
                    }
                    details.paletteIndex = entry;
                    details.sourceId = (encoded >> 1) ^ (0U - (encoded & 1U));
                    details.referencedVoxelCount = references[entry];
                    return finish(NetworkSubChunkRewriteFailure::MappingUnavailable, converted.size());
                }
            }
            auto start = static_cast<std::size_t>(layer.palette.data() - mPayload.data());
            if (!append(mPayload.substr(copied, start - copied))) {
                return finish(NetworkSubChunkRewriteFailure::OutputBudget, converted.size());
            }
            for (std::uint32_t entry = 0; entry < layer.paletteSize; ++entry) {
                auto target = targets[entry];
                if (!target) {
                    target = replacement;
                    ++details.repairedUnusedSlots;
                }
                std::string value;
                wire::appendVarUInt32(value, (*target << 1) ^ (0U - (*target >> 31)));
                if (!append(value)) {
                    details.paletteIndex = entry;
                    return finish(NetworkSubChunkRewriteFailure::OutputBudget, converted.size());
                }
            }
            copied = start + layer.palette.size();
        }
        if (!append(mPayload.substr(copied))) {
            return finish(NetworkSubChunkRewriteFailure::OutputBudget, converted.size());
        }
        output.swap(converted);
        return finish(NetworkSubChunkRewriteFailure::None, output.size());
    }

    template <typename Mapping>
    [[nodiscard]] bool rewritePalettePrefix(
        Mapping&& mapping, std::string& output
    ) const {
        auto prefix = *this;
        prefix.mPayload = mPayload.substr(0, mConsumed);
        return prefix.rewritePalettes(mapping, output);
    }

    [[nodiscard]] std::optional<std::uint32_t> blockNetworkId(std::size_t layerIndex, std::size_t position) const {
        if (layerIndex >= mLayerCount || position >= 4096) { return std::nullopt; }
        auto const& layer = mLayers[layerIndex];
        const auto paletteIndex = BlockPaletteIndex(layer, position);
        std::size_t offset = 0;
        std::uint32_t value = 0;
        for (std::uint32_t index = 0; index <= paletteIndex; ++index) {
            value = *wire::readVarUInt<std::uint32_t>(layer.palette, offset);
        }
        return (value >> 1) ^ (0U - (value & 1U));
    }

    // Visit validated palette slots, including unused slots, then the
    // co-located two-layer voxels. Decode each palette once, not per cell.
    template<class PaletteCheck, class PairCheck>
    [[nodiscard]] bool allTwoLayerBlocksMatch(const PaletteCheck& paletteOk, const PairCheck& pairOk) const {
        if (mLayerCount != 2) return false;
        std::array<std::vector<std::uint32_t>, 2> ids;
        for (std::size_t index = 0; index < ids.size(); ++index) {
            const auto& layer = mLayers[index];
            ids[index].reserve(layer.paletteSize);
            std::size_t offset = 0;
            for (std::uint32_t slot = 0; slot < layer.paletteSize; ++slot) {
                const auto encoded = *wire::readVarUInt<std::uint32_t>(layer.palette, offset);
                const auto id = (encoded >> 1) ^ (0U - (encoded & 1U));
                if (!paletteOk(index, id)) return false;
                ids[index].push_back(id);
            }
        }
        for (std::size_t position = 0; position < 4096; ++position) {
            if (!pairOk(ids[0][BlockPaletteIndex(mLayers[0], position)],
                        ids[1][BlockPaletteIndex(mLayers[1], position)])) return false;
        }
        return true;
    }

private:
    struct Layer {
        unsigned bits = 0;
        std::uint32_t paletteSize = 0;
        std::string_view words;
        std::string_view palette;
    };

    [[nodiscard]] static std::uint32_t BlockPaletteIndex(const Layer& layer, std::size_t position) {
        if (layer.bits == 0) return 0;
        const auto perWord = 32U / layer.bits;
        const auto word = wire::little32(layer.words.substr((position / perWord) * 4, 4));
        return (word >> ((position % perWord) * layer.bits)) & ((1U << layer.bits) - 1U);
    }

    [[nodiscard]] static std::vector<std::uint32_t> CountLayerReferences(const Layer& layer) {
        if (layer.bits == 0) { return {4096}; }
        std::vector<std::uint32_t> references(layer.paletteSize, 0);
        const auto perWord = 32U / layer.bits;
        const auto mask = (1U << layer.bits) - 1U;
        std::size_t position = 0;
        for (std::size_t wordOffset = 0; wordOffset < layer.words.size(); wordOffset += 4) {
            const auto word = wire::little32(layer.words.substr(wordOffset, 4));
            for (unsigned slot = 0; slot < perWord && position < 4096; ++slot, ++position) {
                ++references[(word >> (slot * layer.bits)) & mask];
            }
        }
        return references;
    }

    std::array<Layer, 2> mLayers{};
    std::string_view mPayload;
    std::size_t mLayerCount = 0;
    std::int8_t mAbsoluteY = 0;
    std::size_t mConsumed = 0;
};

} // namespace magicstar::packet_adapters
