#pragma once

#include "MagicStar/PacketAdapters/P1001ChunkDelivery.h"
#include "MagicStar/PacketAdapters/P2225BlockProjection.h"

#include <bit>

namespace magicstar::packet_adapters {

enum class P2225ChunkConversionStatus { Converted, Malformed, Unsupported, TooLarge };
enum class P2225ChunkFailure { None, MissingSource, UnrepresentableTarget, Budget, Malformed, UnsupportedEnvelope };
struct P2225ChunkDiagnostics {
    P2225ChunkFailure failure = P2225ChunkFailure::None;
    std::uint32_t entryIndex = 0;
    std::uint32_t entryCount = 0;
    std::size_t payloadBytes = 0;
    NetworkSubChunkRewriteDiagnostics rewrite;
};
inline constexpr std::size_t kP2225ChunkBodyBudget = 8U * 1024U * 1024U;

namespace detail {
class P2225ChunkCursor {
public:
    explicit P2225ChunkCursor(std::string_view bytes) : mBytes(bytes) {}
    std::uint32_t var32() {
        if (!mValid) { return 0; }
        auto value = wire::readVarUInt<std::uint32_t>(mBytes, mOffset);
        if (!value) { mValid = false; return 0; }
        return *value;
    }
    std::int32_t signed32() {
        auto value = var32();
        return std::bit_cast<std::int32_t>((value >> 1) ^ (0U - (value & 1U)));
    }
    std::uint64_t var64() {
        if (!mValid) { return 0; }
        auto value = wire::readVarUInt<std::uint64_t>(mBytes, mOffset);
        if (!value) { mValid = false; return 0; }
        return *value;
    }
    std::string_view take(std::size_t count) {
        if (!mValid || count > mBytes.size() - mOffset) { mValid = false; return {}; }
        auto bytes = mBytes.substr(mOffset, count);
        mOffset += count;
        return bytes;
    }
    std::uint8_t byte() {
        auto bytes = take(1);
        return bytes.empty() ? 0 : static_cast<std::uint8_t>(bytes[0]);
    }
    bool boolean() {
        auto value = byte();
        if (value > 1) { mValid = false; }
        return value != 0;
    }
    std::string_view slice() { auto length = var32(); return take(length); }
    bool valid() const { return mValid; }
    bool finished() const { return mValid && mOffset == mBytes.size(); }
    std::size_t offset() const { return mOffset; }
    std::size_t remaining() const { return mBytes.size() - mOffset; }
private:
    std::string_view mBytes;
    std::size_t mOffset = 0;
    bool mValid = true;
};

inline void appendP2225ChunkSigned(std::string& bytes, std::int32_t value) {
    auto bits = std::bit_cast<std::uint32_t>(value);
    wire::appendVarUInt32(bytes, (bits << 1) ^ (0U - (bits >> 31)));
}
inline void appendP2225ChunkFixed32(std::string& bytes, std::uint32_t value) {
    for (unsigned index = 0; index < 4; ++index) { bytes.push_back(static_cast<char>(value >> (index * 8))); }
}
} // namespace detail

[[nodiscard]] inline P2225ChunkConversionStatus convertP1001ChunkControlToP2225(
    std::string_view frame, std::string& output
) {
    using Status = P2225ChunkConversionStatus;
    if (frame.size() > kP2225ChunkBodyBudget) { return Status::TooLarge; }
    detail::P2225ChunkCursor cursor(frame);
    auto header = cursor.var32();
    if (!cursor.valid() || header > 0x3fffU) { return Status::Malformed; }
    auto headerSize = cursor.offset();
    auto id = header & 0x3ffU;
    if (id == 135) { return Status::Unsupported; }
    if (id == 129) {
        (void)cursor.boolean();
        if (!cursor.finished()) { return Status::Malformed; }
        std::string converted(frame.substr(0, headerSize));
        converted.push_back('\0');
        output.swap(converted);
        return Status::Converted;
    }
    if (id != 175) { return Status::Unsupported; }
    (void)cursor.signed32();
    auto count = cursor.var32();
    if (!cursor.valid() || cursor.remaining() < 12 || count > (cursor.remaining() - 12) / 3) {
        return Status::Malformed;
    }
    (void)cursor.take(static_cast<std::size_t>(count) * 3);
    (void)cursor.take(12);
    if (!cursor.finished()) { return Status::Malformed; }
    std::string converted(frame);
    output.swap(converted);
    return Status::Converted;
}

[[nodiscard]] inline P2225ChunkConversionStatus convertP2225LevelChunkToP1001(
    std::string_view body, std::string& output
) {
    using Status = P2225ChunkConversionStatus;
    if (body.size() > kP2225ChunkBodyBudget) { return Status::TooLarge; }
    detail::P2225ChunkCursor cursor(body);
    for (unsigned field = 0; field < 3; ++field) { (void)cursor.signed32(); }
    auto positionSize = cursor.offset();
    auto count = cursor.var32();
    auto hasLimit = cursor.boolean();
    auto limit = hasLimit ? cursor.signed32() : 0;
    auto cached = cursor.boolean();
    auto hashCount = cursor.var32();
    if (!cursor.valid() || hashCount > cursor.remaining() / 8) { return Status::Malformed; }
    (void)cursor.take(static_cast<std::size_t>(hashCount) * 8);
    auto payload = cursor.slice();
    auto biomeUpdate = cursor.boolean();
    if (!cursor.finished() || count > 64 || (hasLimit && (limit < -1 || limit > 64))) {
        return Status::Malformed;
    }
    // Inline storage needs its own section/biome parser; never forward unmapped source palettes.
    if (cached || hashCount != 0 || biomeUpdate || count != 0) { return Status::Unsupported; }
    std::string converted(body.substr(0, positionSize));
    wire::appendVarUInt32(converted, !hasLimit ? count : limit == -1 ? 0xffffffffU : 0xfffffffeU);
    if (hasLimit && limit >= 0) {
        // The legacy field is the same highest relative index, without index arithmetic.
        converted.push_back(static_cast<char>(limit));
        converted.push_back('\0');
    }
    converted.push_back('\0');
    wire::appendVarUInt32(converted, static_cast<std::uint32_t>(payload.size()));
    if (payload.size() > kP2225ChunkBodyBudget - converted.size()) { return Status::TooLarge; }
    converted.append(payload);
    output.swap(converted);
    return Status::Converted;
}

[[nodiscard]] inline P2225ChunkConversionStatus convertP2225SubChunkToP1001(
    std::string_view body, std::string& output, std::uint32_t* rejectionReasons = nullptr,
    P2225ChunkDiagnostics* diagnostics = nullptr
) {
    using Status = P2225ChunkConversionStatus;
    P2225ChunkDiagnostics details;
    std::uint32_t reasons = 0;
    auto finish = [&](Status status, P2225ChunkFailure failure) {
        details.failure = failure;
        if (diagnostics) { *diagnostics = details; }
        if (rejectionReasons) { *rejectionReasons = reasons; }
        return status;
    };
    if (rejectionReasons) { *rejectionReasons = 0; }
    if (body.size() > kP2225ChunkBodyBudget) { return finish(Status::TooLarge, P2225ChunkFailure::Budget); }
    detail::P2225ChunkCursor cursor(body);
    bool unsupported = cursor.boolean();
    reasons = unsupported ? 1U : 0U;
    auto dimension = cursor.signed32();
    auto center = cursor.take(12);
    auto count = cursor.var32();
    details.entryCount = count;
    if (!cursor.valid() || count > cursor.remaining() / 10) { return finish(Status::Malformed, P2225ChunkFailure::Malformed); }
    std::string converted(1, '\0');
    detail::appendP2225ChunkSigned(converted, dimension);
    for (unsigned axis = 0; axis < 3; ++axis) {
        detail::appendP2225ChunkSigned(converted, std::bit_cast<std::int32_t>(wire::little32(center.substr(axis * 4, 4))));
    }
    detail::appendP2225ChunkFixed32(converted, count);
    for (std::uint32_t index = 0; index < count; ++index) {
        details.entryIndex = index;
        details.payloadBytes = 0;
        details.rewrite = {};
        auto offsets = cursor.take(3);
        auto result = cursor.byte();
        if (result > 6) { return finish(Status::Malformed, P2225ChunkFailure::Malformed); }
        if (result == 0) { unsupported = true; reasons |= 2U; }
        auto hasPayload = cursor.boolean();
        auto payload = hasPayload ? cursor.slice() : std::string_view{};
        details.payloadBytes = payload.size();
        // Native optional data may be absent for all-air or failed entries. Legacy
        // uncached entries still require a zero-length byte slice in these cases.
        if (!hasPayload && result == 1) { unsupported = true; reasons |= 4U; }
        if (!cursor.valid()) { return finish(Status::Malformed, P2225ChunkFailure::Malformed); }
        std::string mappedPayload;
        if (result == 1 && hasPayload) {
            auto view = NetworkSubChunkView::readPrefix(payload);
            if (!view) { return finish(Status::Malformed, P2225ChunkFailure::Malformed); }
            if (!view->rewritePalettes(projectP2225TerrainBlockToP1001, mappedPayload, &details.rewrite)) {
                if (details.rewrite.failure == NetworkSubChunkRewriteFailure::OutputBudget) {
                    return finish(Status::TooLarge, P2225ChunkFailure::Budget);
                }
                reasons |= 8U;
                auto row = detail::findP2225BlockProjectionRow(details.rewrite.sourceId);
                return finish(Status::Unsupported, row ? P2225ChunkFailure::UnrepresentableTarget
                                                       : P2225ChunkFailure::MissingSource);
            }
            payload = mappedPayload;
        }
        converted.append(offsets);
        converted.push_back(static_cast<char>(result));
        wire::appendVarUInt32(converted, static_cast<std::uint32_t>(payload.size()));
        if (converted.size() > kP2225ChunkBodyBudget || payload.size() > kP2225ChunkBodyBudget - converted.size()) {
            return finish(Status::TooLarge, P2225ChunkFailure::Budget);
        }
        converted.append(payload);
        for (unsigned map = 0; map < 2; ++map) {
            auto type = cursor.byte();
            auto present = cursor.boolean();
            if (type > 4) { return finish(Status::Malformed, P2225ChunkFailure::Malformed); }
            if (present != (type == 1)) { unsupported = true; reasons |= 16U; }
            converted.push_back(static_cast<char>(type));
            if (present) {
                for (unsigned row = 0; row < 16; ++row) {
                    if (cursor.var32() != 16 || !cursor.valid()) { return finish(Status::Malformed, P2225ChunkFailure::Malformed); }
                    auto columns = cursor.take(16);
                    if (!cursor.valid()) { return finish(Status::Malformed, P2225ChunkFailure::Malformed); }
                    if (converted.size() > kP2225ChunkBodyBudget - columns.size()) { return finish(Status::TooLarge, P2225ChunkFailure::Budget); }
                    converted.append(columns);
                }
            }
        }
        auto hasBlob = cursor.boolean();
        if (hasBlob) { (void)cursor.take(8); unsupported = true; reasons |= 32U; }
        if (!cursor.valid()) { return finish(Status::Malformed, P2225ChunkFailure::Malformed); }
        if (converted.size() > kP2225ChunkBodyBudget) { return finish(Status::TooLarge, P2225ChunkFailure::Budget); }
    }
    if (!cursor.finished()) { return finish(Status::Malformed, P2225ChunkFailure::Malformed); }
    if (rejectionReasons) { *rejectionReasons = reasons; }
    if (unsupported) { return finish(Status::Unsupported, P2225ChunkFailure::UnsupportedEnvelope); }
    if (validateUncachedSubChunkBody(converted) != P1001ChunkDeliveryStatus::Uncached) { return finish(Status::Malformed, P2225ChunkFailure::Malformed); }
    output.swap(converted);
    return finish(Status::Converted, P2225ChunkFailure::None);
}

} // namespace magicstar::packet_adapters
