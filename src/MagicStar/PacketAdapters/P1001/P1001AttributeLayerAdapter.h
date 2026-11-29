#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

#include <utility>
#include <vector>

namespace magicstar::packet_adapters {

enum class P1001AttributeLayerStatus { Converted, Invalid, CapacityExceeded };
inline constexpr std::size_t kAttributeLayerBodyBudget = 1024U * 1024U;

namespace attribute_layer {

// This is the pinned native serializer's layout, established by its startup
// roundtrips. In particular, its settings already use a plain float weight.
class NativeBody {
public:
    explicit NativeBody(std::string_view bytes) : mBytes(bytes) {}

    [[nodiscard]] bool read() {
        auto kind = integer();
        if (!kind || *kind > 3) { return false; }
        if (*kind == 0) {
            auto layers = integer();
            if (!layers || *layers > 1024) { return false; }
            for (std::uint32_t layer = 0; layer < *layers; ++layer) {
                if (!text()) { return false; }
                expand(1); // Old native layers have no noise-name concept.
                if (!integer() || !settings() || !environmentList()) { return false; }
            }
        } else {
            if (!text() || !integer()) { return false; }
            if (*kind == 1) {
                if (!settings()) { return false; }
            } else if (*kind == 2) {
                if (!environmentList()) { return false; }
            } else {
                auto names = integer();
                if (!names || *names > 8192) { return false; }
                for (std::uint32_t name = 0; name < *names; ++name) {
                    if (!text()) { return false; }
                }
            }
        }
        return mOffset == mBytes.size();
    }

    [[nodiscard]] bool fits() const { return mAdded <= kAttributeLayerBodyBudget - mBytes.size(); }

    void write(std::string& output) const {
        std::string converted;
        converted.reserve(mBytes.size() + mAdded);
        std::size_t copied = 0;
        for (auto [offset, count] : mExpansions) {
            converted.append(mBytes.substr(copied, offset - copied));
            converted.append(count, '\0');
            copied = offset;
        }
        converted.append(mBytes.substr(copied));
        output.swap(converted);
    }

private:
    [[nodiscard]] std::optional<std::uint32_t> integer() {
        return wire::readVarUInt<std::uint32_t>(mBytes, mOffset);
    }
    [[nodiscard]] bool fixed(std::size_t count) {
        if (count > mBytes.size() - mOffset) { return false; }
        mOffset += count;
        return true;
    }
    [[nodiscard]] std::optional<bool> presence() {
        if (mOffset == mBytes.size()) { return std::nullopt; }
        auto value = static_cast<unsigned char>(mBytes[mOffset++]);
        if (value > 1) { return std::nullopt; }
        return value == 1;
    }
    [[nodiscard]] bool scalar() {
        if (mBytes.size() - mOffset < 4
            || (wire::little32(mBytes.substr(mOffset, 4)) & 0x7f800000U) == 0x7f800000U) { return false; }
        mOffset += 4;
        return true;
    }
    [[nodiscard]] bool optionalScalar() {
        auto present = presence();
        return present && (!*present || scalar());
    }
    [[nodiscard]] bool text() {
        auto size = integer();
        return size && *size <= 4096 && fixed(*size);
    }
    [[nodiscard]] bool settings() {
        return fixed(4) && scalar() && presence().has_value() && presence().has_value();
    }
    [[nodiscard]] bool attribute() {
        auto type = integer();
        if (!type) { return false; }
        switch (*type) {
        case 0: return presence().has_value() && text();
        case 1: return scalar() && text() && optionalScalar() && optionalScalar();
        case 2:
            // Preserve the native four-component colour representation. Its
            // values are not floating scalars and require no colour mapping.
            return fixed(16) && text();
        default: return false;
        }
    }
    [[nodiscard]] bool optionalAttribute() {
        auto present = presence();
        return present && (!*present || attribute());
    }
    [[nodiscard]] bool environmentList() {
        auto count = integer();
        if (!count || *count > 8192 - mAttributes) { return false; }
        mAttributes += *count;
        for (std::uint32_t index = 0; index < *count; ++index) {
            if (!text() || !optionalAttribute() || !attribute() || !optionalAttribute() || !fixed(8) || !text()) {
                return false;
            }
            // Existing counters/easing remain untouched. These new extension
            // defaults do not assert visual equivalence of target transitions.
            expand(5);
        }
        return true;
    }
    void expand(std::size_t count) {
        mExpansions.emplace_back(mOffset, count);
        mAdded += count;
    }

    std::string_view mBytes;
    std::size_t mOffset = 0;
    std::size_t mAdded = 0;
    std::uint32_t mAttributes = 0;
    std::vector<std::pair<std::size_t, std::size_t>> mExpansions;
};

} // namespace attribute_layer

[[nodiscard]] inline P1001AttributeLayerStatus convertP975AttributeLayerBodyToP1001(
    std::string_view body, std::string& output
) {
    if (body.size() > kAttributeLayerBodyBudget) { return P1001AttributeLayerStatus::CapacityExceeded; }
    attribute_layer::NativeBody reader(body);
    if (!reader.read()) { return P1001AttributeLayerStatus::Invalid; }
    if (!reader.fits()) { return P1001AttributeLayerStatus::CapacityExceeded; }
    reader.write(output);
    return P1001AttributeLayerStatus::Converted;
}

} // namespace magicstar::packet_adapters
