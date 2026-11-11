#pragma once

#include "MagicStar/PacketAdapters/PacketWire.h"

#include <array>

namespace magicstar::packet_adapters {

inline constexpr std::size_t kResourcePackBodyBudget = 1024 * 1024;
enum class ResourcePackConversionStatus { Converted, InvalidBody, CapacityExceeded };

namespace detail {
class ResourcePackCursor {
public:
    explicit ResourcePackCursor(std::string_view bytes) : mBytes(bytes) {}
    bool skip(std::size_t size) {
        if (!mValid || size > remaining()) { mValid = false; return false; }
        mOffset += size;
        return true;
    }
    std::uint32_t fixed(unsigned width) {
        auto start = mOffset;
        if (!skip(width)) { return 0; }
        std::uint32_t value = 0;
        for (unsigned byte = 0; byte < width; ++byte) {
            value |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(mBytes[start + byte])) << (byte * 8);
        }
        return value;
    }
    std::uint32_t var32() {
        if (!mValid) { return 0; }
        auto value = wire::readVarUInt<std::uint32_t>(mBytes, mOffset);
        if (!value) { mValid = false; return 0; }
        return *value;
    }
    void boolean() { if (fixed(1) > 1) { mValid = false; } }
    std::string_view string() {
        auto size = var32();
        auto start = mOffset;
        return skip(size) ? mBytes.substr(start, size) : std::string_view{};
    }
    bool count(std::uint32_t count, std::size_t minimum) {
        if (!mValid || count > remaining() / minimum) { mValid = false; }
        return mValid;
    }
    [[nodiscard]] bool valid() const { return mValid; }
    [[nodiscard]] bool complete() const { return mValid && mOffset == mBytes.size(); }
    [[nodiscard]] std::size_t offset() const { return mOffset; }
    [[nodiscard]] std::size_t remaining() const { return mBytes.size() - mOffset; }
private:
    std::string_view mBytes;
    std::size_t mOffset = 0;
    bool mValid = true;
};
inline constexpr std::array<std::string_view, 4> kResourcePackResponseNames{
    "cancel", "downloading", "downloadingfinished", "resourcepackstackfinished"
};
} // namespace detail

[[nodiscard]] inline ResourcePackConversionStatus convertP2225ResourcePacksInfoToP1001(
    std::string_view body, std::string& output
) {
    if (body.size() > kResourcePackBodyBudget) { return ResourcePackConversionStatus::CapacityExceeded; }
    detail::ResourcePackCursor cursor(body);
    for (unsigned flag = 0; flag < 4; ++flag) { cursor.boolean(); }
    cursor.skip(16);
    cursor.string();
    auto countOffset = cursor.offset();
    auto count = cursor.var32();
    auto packsOffset = cursor.offset();
    if (count > 65535 || !cursor.count(count, 32)) { return ResourcePackConversionStatus::InvalidBody; }
    for (std::uint32_t pack = 0; pack < count && cursor.valid(); ++pack) {
        cursor.skip(16);
        cursor.string();
        cursor.skip(8);
        // Keys, identities and download URLs are opaque, bounded wire spans.
        for (unsigned text = 0; text < 3; ++text) { cursor.string(); }
        for (unsigned flag = 0; flag < 3; ++flag) { cursor.boolean(); }
        cursor.string();
    }
    if (!cursor.complete()) { return ResourcePackConversionStatus::InvalidBody; }
    auto size = countOffset + 2 + body.size() - packsOffset;
    if (size > kResourcePackBodyBudget) { return ResourcePackConversionStatus::CapacityExceeded; }
    std::string converted(body.substr(0, countOffset));
    converted.push_back(static_cast<char>(count));
    converted.push_back(static_cast<char>(count >> 8));
    converted.append(body.substr(packsOffset));
    output.swap(converted);
    return ResourcePackConversionStatus::Converted;
}

[[nodiscard]] inline bool validateP2225ResourcePackStack(std::string_view body) {
    if (body.size() > kResourcePackBodyBudget) { return false; }
    detail::ResourcePackCursor cursor(body);
    cursor.boolean();
    auto packs = cursor.var32();
    if (!cursor.count(packs, 3)) { return false; }
    for (std::uint32_t pack = 0; pack < packs && cursor.valid(); ++pack) {
        for (unsigned text = 0; text < 3; ++text) { cursor.string(); }
    }
    cursor.string();
    auto experiments = cursor.fixed(4);
    if (!cursor.count(experiments, 2)) { return false; }
    for (std::uint32_t experiment = 0; experiment < experiments && cursor.valid(); ++experiment) {
        cursor.string();
        cursor.boolean();
    }
    cursor.boolean();
    cursor.boolean();
    return cursor.complete();
}

[[nodiscard]] inline ResourcePackConversionStatus convertP1001ResourcePackResponseToP2225(
    std::string_view frame, std::string& output
) {
    if (frame.size() > kResourcePackBodyBudget) { return ResourcePackConversionStatus::CapacityExceeded; }
    detail::ResourcePackCursor cursor(frame);
    auto header = cursor.var32();
    auto bodyOffset = cursor.offset();
    if (!cursor.valid() || header > 0x3fffU || (header & 0x3ffU) != 8) {
        return ResourcePackConversionStatus::InvalidBody;
    }
    auto response = cursor.fixed(1);
    auto count = cursor.fixed(2);
    auto stringsOffset = cursor.offset();
    if (response < 1 || response > 4 || (response != 2 && count != 0) || !cursor.count(count, 1)) {
        return ResourcePackConversionStatus::InvalidBody;
    }
    for (std::uint32_t pack = 0; pack < count && cursor.valid(); ++pack) { cursor.string(); }
    if (!cursor.complete()) { return ResourcePackConversionStatus::InvalidBody; }
    std::string converted(frame.substr(0, bodyOffset));
    wire::appendVarUInt32(converted, response - 1);
    auto name = detail::kResourcePackResponseNames[response - 1];
    wire::appendVarUInt32(converted, static_cast<std::uint32_t>(name.size()));
    converted.append(name);
    if (response == 2) {
        wire::appendVarUInt32(converted, count);
        converted.append(frame.substr(stringsOffset));
    }
    if (converted.size() > kResourcePackBodyBudget) { return ResourcePackConversionStatus::CapacityExceeded; }
    output.swap(converted);
    return ResourcePackConversionStatus::Converted;
}

[[nodiscard]] inline std::optional<std::uint32_t> validateP2225ResourcePackResponse(std::string_view body) {
    if (body.size() > kResourcePackBodyBudget) { return std::nullopt; }
    detail::ResourcePackCursor cursor(body);
    auto response = cursor.var32();
    if (!cursor.valid() || response >= detail::kResourcePackResponseNames.size()
        || cursor.string() != detail::kResourcePackResponseNames[response]) { return std::nullopt; }
    if (response == 1) {
        auto count = cursor.var32();
        if (!cursor.count(count, 1)) { return std::nullopt; }
        for (std::uint32_t pack = 0; pack < count && cursor.valid(); ++pack) { cursor.string(); }
    }
    return cursor.complete() ? std::optional<std::uint32_t>{response} : std::nullopt;
}

} // namespace magicstar::packet_adapters
