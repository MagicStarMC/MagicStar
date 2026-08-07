#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <span>
#include <string_view>

namespace magicstar::packet_adapters {

enum class ReferencePacketFramingStatus : std::uint8_t {
    Success,
    InvalidVarUInt,
    InvalidPacketId,
    InvalidSubClient,
    ReservedHeaderBits,
    InvalidBatchHeader,
    InvalidCompressionState,
    MissingCompressionMarker,
    InvalidCompressionMarker,
    CompressionMarkerMismatch,
    InvalidPacketLength,
    LengthOverflow,
    WorkspaceTooSmall,
    ScratchTooSmall,
    OutputTooSmall,
    AliasingNotAllowed,
};

enum class ReferencePacketFramingTrust : std::uint8_t {
    ReferenceOnly,
};

struct ReferencePacketFramingSource {
    std::string_view repository;
    std::string_view p975Revision;
    std::string_view p1001Revision;
    std::string_view packetPath;
    std::string_view encoderPath;
    std::string_view decoderPath;
    std::string_view compressionPath;
    std::string_view networkSettingsPath;
    std::string_view packetBlob;
    std::string_view p975EncoderBlob;
    std::string_view p1001EncoderBlob;
    std::string_view p975DecoderBlob;
    std::string_view p1001DecoderBlob;
    std::string_view compressionBlob;
    std::string_view networkSettingsBlob;
    std::string_view licenseSpdx;

    constexpr bool operator==(ReferencePacketFramingSource const&) const = default;
};

inline constexpr ReferencePacketFramingSource kReferencePacketFramingSource{
    "https://github.com/Sandertv/gophertunnel",
    "2fcb63f75180dc8e107abb43a80875bd4e202ccf",
    "6353c49baf32edb06fb6af7a3c9c29baff9e2f6f",
    "minecraft/protocol/packet/packet.go",
    "minecraft/protocol/packet/encoder.go",
    "minecraft/protocol/packet/decoder.go",
    "minecraft/protocol/packet/compression.go",
    "minecraft/protocol/packet/network_settings.go",
    "b2c986b9f4c0fdd6ccbec292398afb5f1c0dfb23",
    "0133538d080cd278daebb9a67cfba8399286a3dc",
    "c4a9953c3a685b216ff994b4d07ff9fc9d7ae6a1",
    "d2fb4e1642ad4d265ad70dd65647158331cf6ac1",
    "ec2191738251f2cd63c23fefbd0903262b36285c",
    "7d0641a021f1d42d1ca37875d887f006871b528f",
    "98c27ef8fc08d39e094d144d824be10fb0e13519",
    "MIT",
};

[[nodiscard]] constexpr bool validReferencePacketFramingSource(
    ReferencePacketFramingSource const& source
) noexcept {
    return source == kReferencePacketFramingSource;
}

struct ReferencePacketFramingReport {
    ReferencePacketFramingStatus status{ReferencePacketFramingStatus::InvalidPacketLength};
    std::size_t consumed{};
    std::size_t written{};

    [[nodiscard]] constexpr bool valid() const noexcept {
        return status == ReferencePacketFramingStatus::Success;
    }
};

struct ReferencePacketFramingEncodeResult {
    ReferencePacketFramingReport report{};
    std::optional<ReferencePacketFramingTrust> trust{};

    [[nodiscard]] constexpr bool valid() const noexcept {
        return report.valid() && trust == ReferencePacketFramingTrust::ReferenceOnly;
    }
};

template <typename Value>
struct ReferencePacketFramingDecodeResult {
    ReferencePacketFramingReport report{};
    std::optional<ReferencePacketFramingTrust> trust{};
    std::optional<Value> value{};

    [[nodiscard]] constexpr bool valid() const noexcept {
        return report.valid() && trust == ReferencePacketFramingTrust::ReferenceOnly &&
            value.has_value();
    }
};

struct ReferencePacketHeader {
    std::uint32_t packetId{};
    std::uint8_t senderSubClient{};
    std::uint8_t targetSubClient{};

    constexpr bool operator==(ReferencePacketHeader const&) const = default;
};

// body borrows from the packet input and is valid only while that input remains unchanged.
struct ReferencePacketView {
    ReferencePacketHeader header{};
    std::span<std::uint8_t const> body{};
};

// bytes borrows a complete encoded packet for the duration of an encode call.
struct ReferencePacketBytes {
    std::span<std::uint8_t const> bytes{};
};

enum class ReferenceCompressionState : std::uint8_t {
    BeforeNegotiation,
    Flate,
    Snappy,
};

enum class ReferenceCompressionDisposition : std::uint8_t {
    Plain,
    NeedsDecompression,
};

// payload borrows from the envelope input. NeedsDecompression payloads are opaque here.
struct ReferenceCompressionEnvelopeView {
    ReferenceCompressionDisposition disposition{ReferenceCompressionDisposition::Plain};
    std::span<std::uint8_t const> payload{};
};

// packets borrows its elements from workspace; each packet body in turn borrows from input.
struct ReferencePlainBatchView {
    std::span<ReferencePacketView const> packets{};
};

namespace reference_packet_framing_detail {

struct VarUInt32 {
    std::uint32_t value{};
    std::size_t size{};
};

[[nodiscard]] constexpr std::size_t varUInt32Size(std::uint32_t value) noexcept {
    std::size_t size = 1;
    while (value >= 0x80) {
        value >>= 7;
        ++size;
    }
    return size;
}

[[nodiscard]] constexpr std::optional<VarUInt32> readCanonicalVarUInt32(
    std::span<std::uint8_t const> input
) noexcept {
    std::uint32_t value = 0;
    for (std::size_t index = 0; index < 5 && index < input.size(); ++index) {
        auto const byte = input[index];
        if (index == 4 && (byte & 0xf0) != 0) {
            return std::nullopt;
        }
        value |= static_cast<std::uint32_t>(byte & 0x7f) << (index * 7);
        if ((byte & 0x80) == 0) {
            auto const size = index + 1;
            if (varUInt32Size(value) != size) {
                return std::nullopt;
            }
            return VarUInt32{value, size};
        }
    }
    return std::nullopt;
}

constexpr std::size_t writeVarUInt32(std::span<std::uint8_t> output,
                                     std::uint32_t value) noexcept {
    std::size_t index = 0;
    do {
        auto byte = static_cast<std::uint8_t>(value & 0x7f);
        value >>= 7;
        if (value != 0) {
            byte |= 0x80;
        }
        output[index++] = byte;
    } while (value != 0);
    return index;
}

[[nodiscard]] constexpr ReferencePacketFramingStatus validateHeader(
    ReferencePacketHeader const& header
) noexcept {
    if (header.packetId == 0 || header.packetId > 1023) {
        return ReferencePacketFramingStatus::InvalidPacketId;
    }
    if (header.senderSubClient > 3 || header.targetSubClient > 3) {
        return ReferencePacketFramingStatus::InvalidSubClient;
    }
    return ReferencePacketFramingStatus::Success;
}

[[nodiscard]] constexpr bool validCompressionState(ReferenceCompressionState state) noexcept {
    return state == ReferenceCompressionState::BeforeNegotiation ||
        state == ReferenceCompressionState::Flate ||
        state == ReferenceCompressionState::Snappy;
}

[[nodiscard]] constexpr std::uint32_t packHeader(ReferencePacketHeader const& header) noexcept {
    return header.packetId | (static_cast<std::uint32_t>(header.senderSubClient) << 10) |
        (static_cast<std::uint32_t>(header.targetSubClient) << 12);
}

struct AddressRange {
    std::uintptr_t begin{};
    std::uintptr_t end{};
};

[[nodiscard]] inline std::optional<AddressRange> checkedAddressRange(
    void const* data, std::size_t size
) noexcept {
    if (size == 0) {
        return AddressRange{};
    }
    if (data == nullptr) {
        return std::nullopt;
    }
    auto const begin = reinterpret_cast<std::uintptr_t>(data);
    if (size > std::numeric_limits<std::uintptr_t>::max() - begin) {
        return std::nullopt;
    }
    return AddressRange{begin, begin + size};
}

[[nodiscard]] constexpr bool overlaps(AddressRange left, AddressRange right) noexcept {
    return left.begin < right.end && right.begin < left.end;
}

[[nodiscard]] constexpr ReferencePacketFramingEncodeResult encodeFailure(
    ReferencePacketFramingStatus status
) noexcept {
    return {{status, 0, 0}, std::nullopt};
}

[[nodiscard]] constexpr ReferencePacketFramingEncodeResult encodeSuccess(
    std::size_t written
) noexcept {
    return {{ReferencePacketFramingStatus::Success, 0, written},
            ReferencePacketFramingTrust::ReferenceOnly};
}

template <typename Value>
[[nodiscard]] constexpr ReferencePacketFramingDecodeResult<Value> decodeFailure(
    ReferencePacketFramingStatus status
) noexcept {
    return {{status, 0, 0}, std::nullopt, std::nullopt};
}

template <typename Value>
[[nodiscard]] constexpr ReferencePacketFramingDecodeResult<Value> decodeSuccess(
    std::size_t consumed, Value value
) noexcept {
    return {{ReferencePacketFramingStatus::Success, consumed, 0},
            ReferencePacketFramingTrust::ReferenceOnly, value};
}

struct PlainBatchValidation {
    ReferencePacketFramingStatus status{ReferencePacketFramingStatus::Success};
    std::size_t count{};
};

} // namespace reference_packet_framing_detail

[[nodiscard]] constexpr ReferencePacketFramingDecodeResult<ReferencePacketView>
decodeReferencePacket(std::span<std::uint8_t const> input) noexcept {
    using namespace reference_packet_framing_detail;
    auto const packed = readCanonicalVarUInt32(input);
    if (!packed.has_value()) {
        return decodeFailure<ReferencePacketView>(ReferencePacketFramingStatus::InvalidVarUInt);
    }
    if ((packed->value & 0xffffc000u) != 0) {
        return decodeFailure<ReferencePacketView>(ReferencePacketFramingStatus::ReservedHeaderBits);
    }
    ReferencePacketHeader const header{
        packed->value & 0x3ffu,
        static_cast<std::uint8_t>((packed->value >> 10) & 0x3u),
        static_cast<std::uint8_t>((packed->value >> 12) & 0x3u),
    };
    auto const status = validateHeader(header);
    if (status != ReferencePacketFramingStatus::Success) {
        return decodeFailure<ReferencePacketView>(status);
    }
    return decodeSuccess(input.size(), ReferencePacketView{header, input.subspan(packed->size)});
}

[[nodiscard]] inline ReferencePacketFramingEncodeResult encodeReferencePacket(
    ReferencePacketHeader const& header, std::span<std::uint8_t const> body,
    std::span<std::uint8_t> output
) noexcept {
    using namespace reference_packet_framing_detail;
    auto const status = validateHeader(header);
    if (status != ReferencePacketFramingStatus::Success) {
        return encodeFailure(status);
    }
    auto const packed = packHeader(header);
    auto const headerSize = varUInt32Size(packed);
    if (body.size() > std::numeric_limits<std::size_t>::max() - headerSize) {
        return encodeFailure(ReferencePacketFramingStatus::LengthOverflow);
    }
    auto const total = headerSize + body.size();
    if (output.size() < total) {
        return encodeFailure(ReferencePacketFramingStatus::OutputTooSmall);
    }
    if (!checkedAddressRange(body.data(), body.size()).has_value() ||
        !checkedAddressRange(output.data(), total).has_value()) {
        return encodeFailure(ReferencePacketFramingStatus::AliasingNotAllowed);
    }

    std::array<std::uint8_t, 5> encodedHeader{};
    writeVarUInt32(encodedHeader, packed);
    if (!body.empty()) {
        std::memmove(output.data() + headerSize, body.data(), body.size());
    }
    std::memcpy(output.data(), encodedHeader.data(), headerSize);
    return encodeSuccess(total);
}

[[nodiscard]] constexpr ReferencePacketFramingDecodeResult<ReferenceCompressionEnvelopeView>
inspectReferenceBatchEnvelope(std::span<std::uint8_t const> input,
                              ReferenceCompressionState state) noexcept {
    using namespace reference_packet_framing_detail;
    if (!validCompressionState(state)) {
        return decodeFailure<ReferenceCompressionEnvelopeView>(
            ReferencePacketFramingStatus::InvalidCompressionState);
    }
    if (input.empty() || input[0] != 0xfe) {
        return decodeFailure<ReferenceCompressionEnvelopeView>(
            ReferencePacketFramingStatus::InvalidBatchHeader);
    }
    if (state == ReferenceCompressionState::BeforeNegotiation) {
        return decodeSuccess(input.size(), ReferenceCompressionEnvelopeView{
            ReferenceCompressionDisposition::Plain, input.subspan(1)});
    }
    if (input.size() < 2) {
        return decodeFailure<ReferenceCompressionEnvelopeView>(
            ReferencePacketFramingStatus::MissingCompressionMarker);
    }

    auto const marker = input[1];
    if (marker == 0xff) {
        return decodeSuccess(input.size(), ReferenceCompressionEnvelopeView{
            ReferenceCompressionDisposition::Plain, input.subspan(2)});
    }
    if (marker > 1) {
        return decodeFailure<ReferenceCompressionEnvelopeView>(
            ReferencePacketFramingStatus::InvalidCompressionMarker);
    }
    auto const expected = state == ReferenceCompressionState::Flate ? 0u : 1u;
    if (marker != expected) {
        return decodeFailure<ReferenceCompressionEnvelopeView>(
            ReferencePacketFramingStatus::CompressionMarkerMismatch);
    }
    return decodeSuccess(input.size(), ReferenceCompressionEnvelopeView{
        ReferenceCompressionDisposition::NeedsDecompression, input.subspan(2)});
}

namespace reference_packet_framing_detail {

[[nodiscard]] constexpr PlainBatchValidation validatePlainBatch(
    std::span<std::uint8_t const> payload
) noexcept {
    std::size_t offset = 0;
    std::size_t count = 0;
    while (offset < payload.size()) {
        auto const length = readCanonicalVarUInt32(payload.subspan(offset));
        if (!length.has_value()) {
            return {ReferencePacketFramingStatus::InvalidVarUInt, 0};
        }
        offset += length->size;
        if (length->value == 0 || length->value > payload.size() - offset) {
            return {ReferencePacketFramingStatus::InvalidPacketLength, 0};
        }
        auto const packet = decodeReferencePacket(payload.subspan(offset, length->value));
        if (!packet.valid()) {
            return {packet.report.status, 0};
        }
        offset += length->value;
        if (count == std::numeric_limits<std::size_t>::max()) {
            return {ReferencePacketFramingStatus::LengthOverflow, 0};
        }
        ++count;
    }
    return {ReferencePacketFramingStatus::Success, count};
}

} // namespace reference_packet_framing_detail

[[nodiscard]] inline ReferencePacketFramingDecodeResult<ReferencePlainBatchView>
decodeReferencePlainBatch(std::span<std::uint8_t const> payload,
                          std::span<ReferencePacketView> workspace) noexcept {
    using namespace reference_packet_framing_detail;
    auto const validation = validatePlainBatch(payload);
    if (validation.status != ReferencePacketFramingStatus::Success) {
        return decodeFailure<ReferencePlainBatchView>(validation.status);
    }
    if (workspace.size() < validation.count) {
        return decodeFailure<ReferencePlainBatchView>(
            ReferencePacketFramingStatus::WorkspaceTooSmall);
    }
    if (validation.count > std::numeric_limits<std::size_t>::max() / sizeof(ReferencePacketView)) {
        return decodeFailure<ReferencePlainBatchView>(ReferencePacketFramingStatus::LengthOverflow);
    }
    auto const inputRange = checkedAddressRange(payload.data(), payload.size());
    auto const workspaceRange = checkedAddressRange(
        workspace.data(), validation.count * sizeof(ReferencePacketView));
    if (!inputRange.has_value() || !workspaceRange.has_value() ||
        overlaps(inputRange.value(), workspaceRange.value())) {
        return decodeFailure<ReferencePlainBatchView>(
            ReferencePacketFramingStatus::AliasingNotAllowed);
    }

    std::size_t offset = 0;
    std::size_t index = 0;
    while (offset < payload.size()) {
        auto const length = readCanonicalVarUInt32(payload.subspan(offset)).value();
        offset += length.size;
        workspace[index++] = decodeReferencePacket(payload.subspan(offset, length.value)).value.value();
        offset += length.value;
    }
    return decodeSuccess(payload.size(), ReferencePlainBatchView{
        {workspace.data(), validation.count}});
}

[[nodiscard]] inline ReferencePacketFramingEncodeResult encodeReferencePlainBatchEnvelope(
    ReferenceCompressionState state, std::span<ReferencePacketBytes const> packets,
    std::span<std::uint8_t> output, std::span<std::uint8_t> scratch
) noexcept {
    using namespace reference_packet_framing_detail;
    if (!validCompressionState(state)) {
        return encodeFailure(ReferencePacketFramingStatus::InvalidCompressionState);
    }
    if (packets.size() >
        std::numeric_limits<std::size_t>::max() / sizeof(ReferencePacketBytes)) {
        return encodeFailure(ReferencePacketFramingStatus::LengthOverflow);
    }
    auto const envelopePrefix = state == ReferenceCompressionState::BeforeNegotiation ? 1u : 2u;
    std::size_t total = envelopePrefix;
    for (auto const& packet : packets) {
        if (packet.bytes.empty() ||
            packet.bytes.size() > std::numeric_limits<std::uint32_t>::max()) {
            return encodeFailure(ReferencePacketFramingStatus::InvalidPacketLength);
        }
        auto const decoded = decodeReferencePacket(packet.bytes);
        if (!decoded.valid()) {
            return encodeFailure(decoded.report.status);
        }
        auto const prefix = varUInt32Size(static_cast<std::uint32_t>(packet.bytes.size()));
        if (prefix > std::numeric_limits<std::size_t>::max() - total ||
            packet.bytes.size() > std::numeric_limits<std::size_t>::max() - total - prefix) {
            return encodeFailure(ReferencePacketFramingStatus::LengthOverflow);
        }
        total += prefix + packet.bytes.size();
    }
    if (output.size() < total) {
        return encodeFailure(ReferencePacketFramingStatus::OutputTooSmall);
    }
    if (scratch.size() < total) {
        return encodeFailure(ReferencePacketFramingStatus::ScratchTooSmall);
    }

    auto const outputRange = checkedAddressRange(output.data(), total);
    auto const scratchRange = checkedAddressRange(scratch.data(), total);
    auto const packetViewsRange = checkedAddressRange(
        packets.data(), packets.size() * sizeof(ReferencePacketBytes));
    if (!outputRange.has_value() || !scratchRange.has_value() ||
        !packetViewsRange.has_value() || overlaps(outputRange.value(), scratchRange.value()) ||
        overlaps(packetViewsRange.value(), scratchRange.value())) {
        return encodeFailure(ReferencePacketFramingStatus::AliasingNotAllowed);
    }
    for (auto const& packet : packets) {
        auto const packetRange = checkedAddressRange(packet.bytes.data(), packet.bytes.size());
        if (!packetRange.has_value() || overlaps(packetRange.value(), scratchRange.value())) {
            return encodeFailure(ReferencePacketFramingStatus::AliasingNotAllowed);
        }
    }

    scratch[0] = 0xfe;
    std::size_t offset = 1;
    if (state != ReferenceCompressionState::BeforeNegotiation) {
        scratch[offset++] = 0xff;
    }
    for (auto const& packet : packets) {
        offset += writeVarUInt32(
            scratch.subspan(offset), static_cast<std::uint32_t>(packet.bytes.size()));
        std::memcpy(scratch.data() + offset, packet.bytes.data(), packet.bytes.size());
        offset += packet.bytes.size();
    }
    std::memmove(output.data(), scratch.data(), total);
    return encodeSuccess(total);
}

static_assert(validReferencePacketFramingSource(kReferencePacketFramingSource));
static_assert(reference_packet_framing_detail::varUInt32Size(0) == 1);
static_assert(reference_packet_framing_detail::varUInt32Size(127) == 1);
static_assert(reference_packet_framing_detail::varUInt32Size(128) == 2);
static_assert(reference_packet_framing_detail::packHeader({1023, 3, 3}) == 0x3fff);
static_assert(reference_packet_framing_detail::validateHeader({1, 0, 0}) ==
              ReferencePacketFramingStatus::Success);
static_assert(reference_packet_framing_detail::validateHeader({0, 0, 0}) ==
              ReferencePacketFramingStatus::InvalidPacketId);

} // namespace magicstar::packet_adapters
