#pragma once

#include "MagicStar/PacketAdapters/PacketWire.h"

#include <array>
#include <bit>

namespace magicstar::packet_adapters {

inline constexpr std::size_t kNetworkSubChunkPayloadBudget = 8U * 1024U * 1024U;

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
            if (bits != 0) {
                std::size_t position = 0;
                auto mask = (1U << bits) - 1U;
                for (std::size_t wordOffset = 0; wordOffset < layer.words.size(); wordOffset += 4) {
                    auto word = wire::little32(layer.words.substr(wordOffset, 4));
                    for (unsigned slot = 0; slot < perWord && position < 4096; ++slot, ++position) {
                        if (((word >> (slot * bits)) & mask) >= layer.paletteSize) { return std::nullopt; }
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
    [[nodiscard]] bool rewritePalettes(Mapping&& mapping, std::string& output) const {
        std::string converted;
        converted.reserve(mPayload.size());
        auto append = [&](std::string_view bytes) {
            if (bytes.size() > kNetworkSubChunkPayloadBudget - converted.size()) { return false; }
            converted.append(bytes);
            return true;
        };
        std::size_t copied = 0;
        for (std::size_t index = 0; index < mLayerCount; ++index) {
            auto const& layer = mLayers[index];
            auto start = static_cast<std::size_t>(layer.palette.data() - mPayload.data());
            if (!append(mPayload.substr(copied, start - copied))) { return false; }
            std::size_t offset = 0;
            for (std::uint32_t entry = 0; entry < layer.paletteSize; ++entry) {
                auto encoded = *wire::readVarUInt<std::uint32_t>(layer.palette, offset);
                auto source = (encoded >> 1) ^ (0U - (encoded & 1U));
                std::optional<std::uint32_t> target = mapping(source);
                if (!target) { return false; }
                std::string value;
                wire::appendVarUInt32(value, (*target << 1) ^ (0U - (*target >> 31)));
                if (!append(value)) { return false; }
            }
            copied = start + layer.palette.size();
        }
        if (!append(mPayload.substr(copied))) { return false; }
        output.swap(converted);
        return true;
    }

    [[nodiscard]] std::optional<std::uint32_t> blockNetworkId(std::size_t layerIndex, std::size_t position) const {
        if (layerIndex >= mLayerCount || position >= 4096) { return std::nullopt; }
        auto const& layer = mLayers[layerIndex];
        std::uint32_t paletteIndex = 0;
        if (layer.bits != 0) {
            auto perWord = 32U / layer.bits;
            auto word = wire::little32(layer.words.substr((position / perWord) * 4, 4));
            paletteIndex = (word >> ((position % perWord) * layer.bits)) & ((1U << layer.bits) - 1U);
        }
        std::size_t offset = 0;
        std::uint32_t value = 0;
        for (std::uint32_t index = 0; index <= paletteIndex; ++index) {
            value = *wire::readVarUInt<std::uint32_t>(layer.palette, offset);
        }
        return (value >> 1) ^ (0U - (value & 1U));
    }

private:
    struct Layer {
        unsigned bits = 0;
        std::uint32_t paletteSize = 0;
        std::string_view words;
        std::string_view palette;
    };
    std::array<Layer, 2> mLayers{};
    std::string_view mPayload;
    std::size_t mLayerCount = 0;
    std::int8_t mAbsoluteY = 0;
    std::size_t mConsumed = 0;
};

} // namespace magicstar::packet_adapters
