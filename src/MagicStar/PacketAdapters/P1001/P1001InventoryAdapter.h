#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

enum class P1001InventoryPacket {
    InventoryContent,
    ArmorEquipment,
};

enum class P1001InventoryStatus {
    Converted,
    InvalidCanonicalBody,
    UnsupportedItemId,
    CapacityExceeded,
};

inline constexpr std::size_t kInventoryBodyBudget = 8U * 1024U * 1024U;

namespace detail {

class InventoryBodyEncoder {
public:
    explicit InventoryBodyEncoder(std::string_view body) : mCanonical(body) {}

    bool inventoryContent() {
        if (!copyVar32()) {
            return false;
        }
        auto slots = copyVar32();
        if (!slots || *slots > mCanonical.size() - mOffset) {
            return fail(P1001InventoryStatus::InvalidCanonicalBody);
        }
        for (std::uint32_t index = 0; index < *slots; ++index) {
            if (!itemInstance()) {
                return false;
            }
        }
        if (!copy(1)) { // FullContainerName.ContainerID
            return false;
        }
        auto dynamic = copyBoolean();
        if (!dynamic || (*dynamic && !copy(4)) || !itemInstance()) {
            return false;
        }
        return finished();
    }

    bool armorEquipment() {
        auto start = mOffset;
        if (!wire::readVarUInt<std::uint64_t>(mCanonical, mOffset)
            || !append(mCanonical.substr(start, mOffset - start))) {
            return fail(P1001InventoryStatus::InvalidCanonicalBody);
        }
        for (unsigned slot = 0; slot < 5; ++slot) {
            if (!itemInstance()) {
                return false;
            }
        }
        return finished();
    }

    [[nodiscard]] P1001InventoryStatus status() const { return mStatus; }
    void publish(std::string& output) { output.swap(mConverted); }

private:
    bool fail(P1001InventoryStatus status) {
        if (mStatus == P1001InventoryStatus::Converted) {
            mStatus = status;
        }
        return false;
    }

    bool append(std::string_view bytes) {
        if (bytes.size() > kInventoryBodyBudget - mConverted.size()) {
            return fail(P1001InventoryStatus::CapacityExceeded);
        }
        mConverted.append(bytes);
        return true;
    }

    bool copy(std::size_t length) {
        if (length > mCanonical.size() - mOffset) {
            return fail(P1001InventoryStatus::InvalidCanonicalBody);
        }
        if (!append(mCanonical.substr(mOffset, length))) {
            return false;
        }
        mOffset += length;
        return true;
    }

    std::optional<std::uint32_t> read32() {
        auto value = wire::readVarUInt<std::uint32_t>(mCanonical, mOffset);
        if (!value) {
            fail(P1001InventoryStatus::InvalidCanonicalBody);
        }
        return value;
    }

    std::optional<std::uint32_t> copyVar32() {
        auto start = mOffset;
        auto value = read32();
        if (!value || !append(mCanonical.substr(start, mOffset - start))) {
            return std::nullopt;
        }
        return value;
    }

    std::optional<bool> copyBoolean() {
        if (mOffset == mCanonical.size() || static_cast<std::uint8_t>(mCanonical[mOffset]) > 1) {
            fail(P1001InventoryStatus::InvalidCanonicalBody);
            return std::nullopt;
        }
        bool value = mCanonical[mOffset] == 1;
        if (!copy(1)) {
            return std::nullopt;
        }
        return value;
    }

    bool appendVar32(std::uint32_t value) {
        std::string encoded;
        wire::appendVarUInt32(encoded, value);
        return append(encoded);
    }

    bool itemInstance() {
        auto encodedId = read32();
        if (!encodedId) {
            return false;
        }
        auto idBits = (*encodedId >> 1) ^ (0U - (*encodedId & 1U));
        auto id = std::bit_cast<std::int32_t>(idBits);
        if (id == 0) {
            // Legacy air contains only its ID; the new representation still requires every empty prefix field.
            return append(std::string_view("\0\0\0\0\0\0\0\0", 8));
        }
        if (id < std::numeric_limits<std::int16_t>::min() || id > std::numeric_limits<std::int16_t>::max()) {
            return fail(P1001InventoryStatus::UnsupportedItemId);
        }
        char itemId[2]{static_cast<char>(idBits & 0xffU), static_cast<char>((idBits >> 8) & 0xffU)};
        if (!append(std::string_view(itemId, 2)) || !copy(2) || !copyVar32()) {
            return false;
        }
        auto hasNetId = copyBoolean();
        if (!hasNetId) {
            return false;
        }
        if (*hasNetId && (!appendVar32(0) || !copyVar32())) {
            return false;
        }
        auto blockId = read32();
        if (!blockId || !appendVar32((*blockId >> 1) ^ (0U - (*blockId & 1U)))) {
            return false;
        }
        auto extraStart = mOffset;
        auto extraLength = read32();
        if (!extraLength || *extraLength > mCanonical.size() - mOffset) {
            return fail(P1001InventoryStatus::InvalidCanonicalBody);
        }
        // Both schemas use the same byte-slice extra-data format. It stays opaque and is never logged or retained.
        return append(mCanonical.substr(extraStart, mOffset - extraStart)) && copy(*extraLength);
    }

    bool finished() {
        return mOffset == mCanonical.size() || fail(P1001InventoryStatus::InvalidCanonicalBody);
    }

    std::string_view mCanonical;
    std::size_t mOffset = 0;
    std::string mConverted;
    P1001InventoryStatus mStatus = P1001InventoryStatus::Converted;
};

} // namespace detail

[[nodiscard]] inline P1001InventoryStatus convertP975InventoryBodyToP1001(
    P1001InventoryPacket packet,
    std::string_view canonicalBody,
    std::string& clientBody
) {
    if (canonicalBody.size() > kInventoryBodyBudget) {
        return P1001InventoryStatus::CapacityExceeded;
    }
    detail::InventoryBodyEncoder encoder(canonicalBody);
    bool encoded = false;
    switch (packet) {
    case P1001InventoryPacket::InventoryContent: encoded = encoder.inventoryContent(); break;
    case P1001InventoryPacket::ArmorEquipment: encoded = encoder.armorEquipment(); break;
    default: return P1001InventoryStatus::InvalidCanonicalBody;
    }
    if (!encoded) {
        return encoder.status();
    }
    encoder.publish(clientBody);
    return P1001InventoryStatus::Converted;
}

} // namespace magicstar::packet_adapters
