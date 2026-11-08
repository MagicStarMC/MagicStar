#pragma once

#include "MagicStar/PacketAdapters/PacketWire.h"

#include <bit>

namespace magicstar::packet_adapters {

enum class P1001TransactionStatus { Converted, Invalid, Unsupported, CapacityExceeded, Unchanged };
inline constexpr std::size_t kTransactionFrameBudget = 1024U * 1024U;

namespace transaction_detail {

class TransactionEncoder {
public:
    explicit TransactionEncoder(std::string_view frame) : mFrame(frame) {}

    bool encode() {
        auto header = copyVar<std::uint32_t>();
        if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 30) {
            return false;
        }
        auto requestBits = copyVar<std::uint32_t>();
        if (!requestBits) {
            return false;
        }
        auto request = signedValue(*requestBits);
        bool hasLegacy = request < -1 && (request & 1) == 0;
        if (!expectBoolean(hasLegacy)) {
            return false;
        }
        if (hasLegacy && !legacySlots()) {
            return false;
        }
        if (!expectBoolean(true)) {
            return false;
        }
        auto type = copyVar<std::uint32_t>();
        if (!type || *type > 4) {
            return unsupported();
        }
        if (!expectBoolean(true)) {
            return false;
        }
        if (!inventoryActions()) {
            return false;
        }
        switch (*type) {
        case 0: case 1: break;
        case 2:
            if (!unsignedAction() || !byteAsVar() || !copyVar<std::uint32_t>()
                || !copyVar<std::uint32_t>() || !copyVar<std::uint32_t>() || !faceAsVar()
                || !copyVar<std::uint32_t>() || !itemInstance() || !copyFloatScalars(6)
                || !copyVar<std::uint32_t>() || !byteAsVar() || !copy(1)) {
                return false;
            }
            break;
        case 3:
            if (!copyVar<std::uint64_t>() || !unsignedAction() || !copyVar<std::uint32_t>()
                || !itemInstance() || !copyFloatScalars(6)) {
                return false;
            }
            break;
        case 4:
            if (!unsignedAction() || !copyVar<std::uint32_t>() || !itemInstance() || !copyFloatScalars(3)) {
                return false;
            }
            break;
        }
        return mOffset == mFrame.size();
    }

    P1001TransactionStatus playerAuthInput() {
        auto header = copyVar<std::uint32_t>();
        if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 144 || !copyFloatScalars(8)) {
            return mStatus;
        }
        auto flags = inputFlags();
        if (!flags || !copyVar<std::uint32_t>() || !copyVar<std::uint32_t>() || !copyVar<std::uint32_t>()
            || !copyFloatScalars(2) || !copyVar<std::uint64_t>() || !copyFloatScalars(3)) {
            return mStatus;
        }
        bool hasInteraction = (*flags & (std::uint64_t{1} << 34)) != 0;
        if (hasInteraction && !playerInventoryAction()) {
            return mStatus;
        }
        bool hasVehicle = (*flags & (std::uint64_t{1} << 45)) != 0;
        bool hasComplexTail = (*flags & ((std::uint64_t{1} << 35) | (std::uint64_t{1} << 36))) != 0;
        if (hasComplexTail) {
            // These unchanged optional schemas remain the native decoder's responsibility, including exact end.
            if (remaining() < 28 + (hasVehicle ? 9U : 0U) || !copy(remaining())) {
                return mStatus;
            }
        } else if ((hasVehicle && (!copyFloatScalars(2) || !copyVar<std::uint64_t>()))
                   || !copyFloatScalars(7) || mOffset != mFrame.size()) {
            return mStatus;
        }
        return hasInteraction ? P1001TransactionStatus::Converted : P1001TransactionStatus::Unchanged;
    }

    P1001TransactionStatus status() const { return mStatus; }
    void publish(std::string& output) { output.swap(mCanonical); }

private:
    static std::int32_t signedValue(std::uint32_t zigzag) {
        return std::bit_cast<std::int32_t>((zigzag >> 1) ^ (0U - (zigzag & 1U)));
    }
    std::size_t remaining() const { return mFrame.size() - mOffset; }
    bool unsupported() {
        mStatus = P1001TransactionStatus::Unsupported;
        return false;
    }
    bool append(std::string_view bytes) {
        if (bytes.size() > kTransactionFrameBudget - mCanonical.size()) {
            mStatus = P1001TransactionStatus::CapacityExceeded;
            return false;
        }
        mCanonical.append(bytes);
        return true;
    }
    bool appendVar(std::uint32_t value) {
        std::string bytes;
        wire::appendVarUInt32(bytes, value);
        return append(bytes);
    }
    bool copy(std::size_t size) {
        if (size > remaining() || !append(mFrame.substr(mOffset, size))) {
            return false;
        }
        mOffset += size;
        return true;
    }
    template <typename UInt> std::optional<UInt> copyVar() {
        auto start = mOffset;
        auto value = wire::readVarUInt<UInt>(mFrame, mOffset);
        if (!value || !append(mFrame.substr(start, mOffset - start))) {
            return std::nullopt;
        }
        return value;
    }
    bool expectBoolean(bool expected) {
        if (remaining() == 0 || static_cast<std::uint8_t>(mFrame[mOffset]) != (expected ? 1 : 0)) {
            return false;
        }
        ++mOffset;
        return true;
    }
    bool copyByteSlice() {
        auto size = copyVar<std::uint32_t>();
        return size && copy(*size);
    }
    bool byteAsVar() {
        if (remaining() == 0) {
            return false;
        }
        return appendVar(static_cast<std::uint8_t>(mFrame[mOffset++]));
    }
    bool faceAsVar() {
        if (remaining() == 0) {
            return false;
        }
        // The new byte represents the numeric face, including 255; canonical uses signed int32 encoding.
        return appendVar(static_cast<std::uint32_t>(static_cast<std::uint8_t>(mFrame[mOffset++])) << 1);
    }
    bool unsignedAction() {
        auto bits = wire::readVarUInt<std::uint32_t>(mFrame, mOffset);
        if (!bits) {
            return false;
        }
        auto action = signedValue(*bits);
        return action >= 0 ? appendVar(static_cast<std::uint32_t>(action)) : unsupported();
    }
    bool copyFloatScalars(unsigned count) {
        auto size = static_cast<std::size_t>(count) * 4;
        if (size > remaining()) {
            return false;
        }
        for (std::size_t index = 0; index < size; index += 4) {
            if ((wire::little32(mFrame.substr(mOffset + index, 4)) & 0x7f800000U) == 0x7f800000U) {
                return false;
            }
        }
        return copy(size);
    }
    std::optional<std::uint64_t> inputFlags() {
        auto start = mOffset;
        std::uint64_t lowFlags = 0;
        for (unsigned shift = 0; shift < 65; shift += 7) {
            if (remaining() == 0) {
                return std::nullopt;
            }
            auto byte = static_cast<std::uint8_t>(mFrame[mOffset++]);
            auto payload = static_cast<std::uint8_t>(byte & 0x7fU);
            if (shift == 63 && payload > 3) {
                return std::nullopt;
            }
            // Bit 64 is validated/preserved on the wire; all four routing flags are in the low 64 bits.
            lowFlags |= static_cast<std::uint64_t>(payload) << shift;
            if ((byte & 0x80U) == 0) {
                if ((shift != 0 && payload == 0) || !append(mFrame.substr(start, mOffset - start))) {
                    return std::nullopt;
                }
                return lowFlags;
            }
        }
        return std::nullopt;
    }
    bool legacySlots() {
        auto count = copyVar<std::uint32_t>();
        if (!count || *count > remaining() / 2) {
            return false;
        }
        for (std::uint32_t index = 0; index < *count; ++index) {
            if (!copy(1) || !copyByteSlice()) {
                return false;
            }
        }
        return true;
    }
    bool inventoryActions() {
        auto count = copyVar<std::uint32_t>();
        if (!count || *count > remaining()) {
            return false;
        }
        for (std::uint32_t index = 0; index < *count; ++index) {
            if (!inventoryAction()) {
                return false;
            }
        }
        return true;
    }
    bool playerInventoryAction() {
        auto requestBits = copyVar<std::uint32_t>();
        if (!requestBits) {
            return false;
        }
        auto request = signedValue(*requestBits);
        if (request < -1 && (request & 1) == 0 && !legacySlots()) {
            return false;
        }
        return inventoryActions() && copyVar<std::uint32_t>() && copyVar<std::uint32_t>()
            && copyVar<std::uint32_t>() && copyVar<std::uint32_t>() && copyVar<std::uint32_t>()
            && copyVar<std::uint32_t>() && copyVar<std::uint32_t>() && itemInstance()
            && copyFloatScalars(6) && copyVar<std::uint32_t>() && byteAsVar() && copy(1);
    }
    bool inventoryAction() {
        auto source = copyVar<std::uint32_t>();
        if (!source) {
            return false;
        }
        if (*source > 3 && *source != 99999) {
            return unsupported();
        }
        bool hasContainer = *source == 0 || *source == 99999;
        if (!expectBoolean(true) || !expectBoolean(hasContainer)) {
            return false;
        }
        if (hasContainer) {
            if (remaining() == 0) {
                return false;
            }
            auto bits = static_cast<std::uint32_t>(static_cast<std::uint8_t>(mFrame[mOffset++]));
            auto signedBits = (bits & 0x80U) ? (bits | 0xffffff00U) : bits;
            if (!appendVar((signedBits << 1) ^ (0U - (signedBits >> 31)))) {
                return false;
            }
        }
        if (!expectBoolean(true) || !expectBoolean(*source == 2)
            || (*source == 2 && !copyVar<std::uint32_t>()) || !copyVar<std::uint32_t>()) {
            return false;
        }
        return itemInstance() && itemInstance();
    }
    bool itemInstance() {
        if (remaining() < 4) {
            return false;
        }
        auto start = mOffset;
        auto low = static_cast<std::uint32_t>(static_cast<std::uint8_t>(mFrame[mOffset]));
        auto high = static_cast<std::uint32_t>(static_cast<std::uint8_t>(mFrame[mOffset + 1]));
        auto idBits = low | (high << 8);
        if ((idBits & 0x8000U) != 0) {
            idBits |= 0xffff0000U;
        }
        mOffset += 4;
        auto metadataStart = mOffset;
        auto metadata = wire::readVarUInt<std::uint32_t>(mFrame, mOffset);
        if (!metadata || remaining() == 0 || static_cast<std::uint8_t>(mFrame[mOffset]) > 1) {
            return false;
        }
        auto hasNetId = mFrame[mOffset++] == 1;
        auto prefixEnd = mOffset;
        auto netStart = mOffset;
        if (hasNetId) {
            auto tag = wire::readVarUInt<std::uint32_t>(mFrame, mOffset);
            if (!tag) {
                return false;
            }
            if (*tag != 0) {
                return unsupported();
            }
            netStart = mOffset;
            if (!wire::readVarUInt<std::uint32_t>(mFrame, mOffset)) {
                return false;
            }
        }
        auto netEnd = mOffset;
        auto block = wire::readVarUInt<std::uint32_t>(mFrame, mOffset);
        auto extraStart = mOffset;
        auto extra = wire::readVarUInt<std::uint32_t>(mFrame, mOffset);
        if (!block || !extra || *extra > remaining()) {
            return false;
        }
        if (idBits == 0) {
            if (mFrame[start + 2] != 0 || mFrame[start + 3] != 0 || *metadata != 0
                || hasNetId || *block != 0 || *extra != 0) {
                return unsupported();
            }
            return appendVar(0);
        }
        auto extraEnd = mOffset + *extra;
        bool encoded = appendVar((idBits << 1) ^ (0U - (idBits >> 31)))
            && append(mFrame.substr(start + 2, 2))
            && append(mFrame.substr(metadataStart, prefixEnd - metadataStart))
            && append(mFrame.substr(netStart, netEnd - netStart))
            && appendVar((*block << 1) ^ (0U - (*block >> 31)))
            && append(mFrame.substr(extraStart, extraEnd - extraStart));
        mOffset = extraEnd;
        return encoded;
    }

    std::string_view mFrame;
    std::size_t mOffset = 0;
    std::string mCanonical;
    P1001TransactionStatus mStatus = P1001TransactionStatus::Invalid;
};

} // namespace transaction_detail

[[nodiscard]] inline P1001TransactionStatus convertP1001TransactionFrameToP975(
    std::string_view clientFrame, std::string& canonicalFrame
) {
    if (clientFrame.size() > kTransactionFrameBudget) {
        return P1001TransactionStatus::CapacityExceeded;
    }
    transaction_detail::TransactionEncoder encoder(clientFrame);
    if (!encoder.encode()) {
        return encoder.status();
    }
    encoder.publish(canonicalFrame);
    return P1001TransactionStatus::Converted;
}

[[nodiscard]] inline P1001TransactionStatus convertP1001PlayerAuthInputFrameToP975(
    std::string_view clientFrame, std::string& canonicalFrame
) {
    if (clientFrame.size() > kTransactionFrameBudget) {
        return P1001TransactionStatus::CapacityExceeded;
    }
    transaction_detail::TransactionEncoder encoder(clientFrame);
    auto status = encoder.playerAuthInput();
    if (status == P1001TransactionStatus::Converted) {
        encoder.publish(canonicalFrame);
    }
    return status;
}

} // namespace magicstar::packet_adapters
