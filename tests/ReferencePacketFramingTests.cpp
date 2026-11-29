#include "MagicStar/PacketAdapters/Common/ReferenceBootstrapCodec.h"
#include "MagicStar/PacketAdapters/Common/ReferencePacketFraming.h"
#include "MagicStar/PacketAdapters/Common/TargetIdentityEvidence.h"
#include "MagicStar/ProtocolRegistry.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace magicstar::tests {

namespace {

using namespace packet_adapters;

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string{message});
    }
}

template <typename Result>
void requireFailure(Result const& result, ReferencePacketFramingStatus status,
                    std::string_view message) {
    require(!result.valid(), message);
    require(result.report.status == status, message);
    require(result.report.consumed == 0 && result.report.written == 0, message);
    require(!result.trust.has_value(), message);
}

template <typename Value>
void requireDecodeFailure(ReferencePacketFramingDecodeResult<Value> const& result,
                          ReferencePacketFramingStatus status, std::string_view message) {
    requireFailure(result, status, message);
    require(!result.value.has_value(), message);
}

template <typename Container>
void requireFilled(Container const& bytes, std::uint8_t fill, std::string_view message) {
    require(std::all_of(bytes.begin(), bytes.end(), [=](auto byte) { return byte == fill; }),
            message);
}

std::vector<std::uint8_t> encodePacket(ReferencePacketHeader header,
                                       std::span<std::uint8_t const> body = {}) {
    std::vector<std::uint8_t> output(body.size() + 5);
    auto result = encodeReferencePacket(header, body, output);
    require(result.valid(), "packet helper encode failed");
    output.resize(result.report.written);
    return output;
}

void appendVarUInt(std::vector<std::uint8_t>& output, std::uint32_t value) {
    do {
        auto byte = static_cast<std::uint8_t>(value & 0x7f);
        value >>= 7;
        output.push_back(static_cast<std::uint8_t>(byte | (value == 0 ? 0 : 0x80)));
    } while (value != 0);
}

void appendEntry(std::vector<std::uint8_t>& payload,
                 std::span<std::uint8_t const> packet) {
    appendVarUInt(payload, static_cast<std::uint32_t>(packet.size()));
    payload.insert(payload.end(), packet.begin(), packet.end());
}

void requireWorkspaceSentinel(std::span<ReferencePacketView const> workspace,
                              std::uint8_t const* sentinelBody,
                              std::string_view message) {
    for (auto const& view : workspace) {
        require(view.header == ReferencePacketHeader{777, 2, 3}, message);
        require(view.body.data() == sentinelBody && view.body.size() == 1, message);
    }
}

void testSourceAndTypeIsolation() {
    auto const& source = kReferencePacketFramingSource;
    require(source.repository == "https://github.com/Sandertv/gophertunnel",
            "framing repository mismatch");
    require(source.p975Revision == "2fcb63f75180dc8e107abb43a80875bd4e202ccf",
            "framing p975 revision mismatch");
    require(source.p1001Revision == "6353c49baf32edb06fb6af7a3c9c29baff9e2f6f",
            "framing p1001 revision mismatch");
    require(source.packetPath == "minecraft/protocol/packet/packet.go",
            "framing packet path mismatch");
    require(source.encoderPath == "minecraft/protocol/packet/encoder.go",
            "framing encoder path mismatch");
    require(source.decoderPath == "minecraft/protocol/packet/decoder.go",
            "framing decoder path mismatch");
    require(source.compressionPath == "minecraft/protocol/packet/compression.go",
            "framing compression path mismatch");
    require(source.networkSettingsPath == "minecraft/protocol/packet/network_settings.go",
            "framing network settings path mismatch");
    require(source.packetBlob == "b2c986b9f4c0fdd6ccbec292398afb5f1c0dfb23",
            "framing packet blob mismatch");
    require(source.p975EncoderBlob == "0133538d080cd278daebb9a67cfba8399286a3dc",
            "framing p975 encoder blob mismatch");
    require(source.p1001EncoderBlob == "c4a9953c3a685b216ff994b4d07ff9fc9d7ae6a1",
            "framing p1001 encoder blob mismatch");
    require(source.p975DecoderBlob == "d2fb4e1642ad4d265ad70dd65647158331cf6ac1",
            "framing p975 decoder blob mismatch");
    require(source.p1001DecoderBlob == "ec2191738251f2cd63c23fefbd0903262b36285c",
            "framing p1001 decoder blob mismatch");
    require(source.compressionBlob == "7d0641a021f1d42d1ca37875d887f006871b528f",
            "framing compression blob mismatch");
    require(source.networkSettingsBlob == "98c27ef8fc08d39e094d144d824be10fb0e13519",
            "framing network settings blob mismatch");
    require(source.licenseSpdx == "MIT", "framing license mismatch");
    require(validReferencePacketFramingSource(source), "canonical framing source rejected");

    constexpr std::array<std::string_view ReferencePacketFramingSource::*, 16> fields{{
        &ReferencePacketFramingSource::repository,
        &ReferencePacketFramingSource::p975Revision,
        &ReferencePacketFramingSource::p1001Revision,
        &ReferencePacketFramingSource::packetPath,
        &ReferencePacketFramingSource::encoderPath,
        &ReferencePacketFramingSource::decoderPath,
        &ReferencePacketFramingSource::compressionPath,
        &ReferencePacketFramingSource::networkSettingsPath,
        &ReferencePacketFramingSource::packetBlob,
        &ReferencePacketFramingSource::p975EncoderBlob,
        &ReferencePacketFramingSource::p1001EncoderBlob,
        &ReferencePacketFramingSource::p975DecoderBlob,
        &ReferencePacketFramingSource::p1001DecoderBlob,
        &ReferencePacketFramingSource::compressionBlob,
        &ReferencePacketFramingSource::networkSettingsBlob,
        &ReferencePacketFramingSource::licenseSpdx,
    }};
    for (auto field : fields) {
        auto changed = source;
        changed.*field = "changed";
        require(!validReferencePacketFramingSource(changed),
                "changed framing source field accepted");
    }

    static_assert(!std::is_same_v<ReferencePacketFramingTrust, EvidenceState>);
    static_assert(!std::is_same_v<ReferencePacketFramingReport, ConversionReport>);
    static_assert(!std::is_same_v<ReferencePacketFramingTrust, ReferenceBootstrapCodecTrust>);
    static_assert(!std::is_same_v<ReferencePacketFramingReport, ReferenceBootstrapCodecReport>);
}

void testPacketFraming() {
    constexpr std::array<std::uint32_t, 5> ids{{1, 127, 128, 193, 1023}};
    constexpr std::array<std::uint8_t, 3> body{{0x10, 0x20, 0x30}};
    for (auto id : ids) {
        for (std::uint8_t sender = 0; sender < 4; ++sender) {
            for (std::uint8_t target = 0; target < 4; ++target) {
                for (bool withBody : {false, true}) {
                    auto selectedBody = withBody ? std::span<std::uint8_t const>{body}
                                                 : std::span<std::uint8_t const>{};
                    std::array<std::uint8_t, 8> encoded{};
                    auto encodedResult = encodeReferencePacket(
                        {id, sender, target}, selectedBody, encoded);
                    require(encodedResult.valid(), "valid packet encode failed");
                    require(encodedResult.report.consumed == 0 &&
                                encodedResult.report.written > selectedBody.size(),
                            "packet encode accounting mismatch");
                    auto bytes = std::span<std::uint8_t const>{encoded}.first(
                        encodedResult.report.written);
                    auto decoded = decodeReferencePacket(bytes);
                    require(decoded.valid(), "valid packet decode failed");
                    require(decoded.report.consumed == bytes.size() &&
                                decoded.report.written == 0,
                            "packet decode accounting mismatch");
                    require(decoded.value->header == ReferencePacketHeader{id, sender, target},
                            "packet header round trip mismatch");
                    require(std::equal(decoded.value->body.begin(), decoded.value->body.end(),
                                       selectedBody.begin(), selectedBody.end()),
                            "packet body round trip mismatch");
                    require(decoded.value->body.data() ==
                                bytes.data() + (bytes.size() - selectedBody.size()),
                            "packet body did not borrow input");
                }
            }
        }
    }

    std::array<std::uint8_t, 8> unchanged{};
    unchanged.fill(0xa5);
    for (auto header : {ReferencePacketHeader{0, 0, 0}, ReferencePacketHeader{1024, 0, 0}}) {
        auto before = unchanged;
        requireFailure(encodeReferencePacket(header, body, unchanged),
                       ReferencePacketFramingStatus::InvalidPacketId,
                       "invalid packet ID encoded");
        require(unchanged == before, "invalid packet ID changed output");
    }
    for (auto header : {ReferencePacketHeader{1, 4, 0}, ReferencePacketHeader{1, 0, 4}}) {
        auto before = unchanged;
        requireFailure(encodeReferencePacket(header, body, unchanged),
                       ReferencePacketFramingStatus::InvalidSubClient,
                       "invalid subclient encoded");
        require(unchanged == before, "invalid subclient changed output");
    }
    auto before = unchanged;
    requireFailure(encodeReferencePacket({1, 0, 0}, body,
                                         std::span<std::uint8_t>{unchanged}.first(3)),
                   ReferencePacketFramingStatus::OutputTooSmall,
                   "small packet output accepted");
    require(unchanged == before, "small packet output changed");

    constexpr std::array<std::uint8_t, 1> idZero{{0x00}};
    constexpr std::array<std::uint8_t, 2> id1024{{0x80, 0x08}};
    constexpr std::array<std::uint8_t, 3> reserved14{{0x80, 0x80, 0x01}};
    requireDecodeFailure(decodeReferencePacket(idZero),
                         ReferencePacketFramingStatus::InvalidPacketId,
                         "zero packet ID accepted");
    requireDecodeFailure(decodeReferencePacket(id1024),
                         ReferencePacketFramingStatus::InvalidPacketId,
                         "packed 1024 accepted");
    requireDecodeFailure(decodeReferencePacket(reserved14),
                         ReferencePacketFramingStatus::ReservedHeaderBits,
                         "reserved packet header bits accepted");
    constexpr std::array<std::uint8_t, 2> nonShortest{{0x81, 0x00}};
    constexpr std::array<std::uint8_t, 5> unterminated{{0x80, 0x80, 0x80, 0x80, 0x80}};
    constexpr std::array<std::uint8_t, 5> fifthOverflow{{0xff, 0xff, 0xff, 0xff, 0x10}};
    for (auto malformed : {std::span<std::uint8_t const>{nonShortest},
                           std::span<std::uint8_t const>{unterminated},
                           std::span<std::uint8_t const>{fifthOverflow}}) {
        requireDecodeFailure(decodeReferencePacket(malformed),
                             ReferencePacketFramingStatus::InvalidVarUInt,
                             "malformed packet varuint accepted");
    }

    constexpr std::array<std::uint8_t, 4> expected{{1, 0x10, 0x20, 0x30}};
    for (int mode = 0; mode < 3; ++mode) {
        std::array<std::uint8_t, 8> storage{};
        std::copy(body.begin(), body.end(), storage.begin() + (mode == 2 ? 1 : 0));
        auto input = std::span<std::uint8_t const>{storage}.subspan(mode == 2 ? 1 : 0, 3);
        auto output = std::span<std::uint8_t>{storage}.subspan(mode == 1 ? 1 : 0, 4);
        auto result = encodeReferencePacket({1, 0, 0}, input, output);
        require(result.valid() && std::equal(expected.begin(), expected.end(), output.begin()),
                "overlapping packet encode failed");
    }
}

void testEnvelopeInspection() {
    constexpr std::array<std::uint8_t, 3> before{{0xfe, 0x11, 0x22}};
    auto plain = inspectReferenceBatchEnvelope(before, ReferenceCompressionState::BeforeNegotiation);
    require(plain.valid() && plain.value->disposition == ReferenceCompressionDisposition::Plain &&
                plain.value->payload.data() == before.data() + 1 &&
                plain.value->payload.size() == 2 && plain.report.consumed == before.size(),
            "before-negotiation envelope mismatch");

    constexpr std::array<std::uint8_t, 4> postPlain{{0xfe, 0xff, 0x11, 0x22}};
    for (auto state : {ReferenceCompressionState::Flate, ReferenceCompressionState::Snappy}) {
        auto result = inspectReferenceBatchEnvelope(postPlain, state);
        require(result.valid() && result.value->disposition == ReferenceCompressionDisposition::Plain &&
                    result.value->payload.data() == postPlain.data() + 2 &&
                    result.value->payload.size() == 2,
                "post-negotiation plain envelope mismatch");
    }
    constexpr std::array<std::uint8_t, 4> flate{{0xfe, 0x00, 0x80, 0x80}};
    constexpr std::array<std::uint8_t, 4> snappy{{0xfe, 0x01, 0x80, 0x80}};
    for (auto sample : {std::pair{std::span<std::uint8_t const>{flate},
                                  ReferenceCompressionState::Flate},
                        std::pair{std::span<std::uint8_t const>{snappy},
                                  ReferenceCompressionState::Snappy}}) {
        auto result = inspectReferenceBatchEnvelope(sample.first, sample.second);
        require(result.valid() &&
                    result.value->disposition == ReferenceCompressionDisposition::NeedsDecompression &&
                    result.value->payload.data() == sample.first.data() + 2 &&
                    result.value->payload.size() == 2,
                "compressed envelope classification mismatch");
    }

    constexpr std::array<std::uint8_t, 1> wrongHeader{{0xfd}};
    constexpr std::array<std::uint8_t, 1> missingMarker{{0xfe}};
    constexpr std::array<std::uint8_t, 2> unknownMarker{{0xfe, 0x02}};
    requireDecodeFailure(inspectReferenceBatchEnvelope({}, ReferenceCompressionState::BeforeNegotiation),
                         ReferencePacketFramingStatus::InvalidBatchHeader,
                         "empty envelope accepted");
    requireDecodeFailure(inspectReferenceBatchEnvelope(wrongHeader, ReferenceCompressionState::Flate),
                         ReferencePacketFramingStatus::InvalidBatchHeader,
                         "wrong batch header accepted");
    requireDecodeFailure(inspectReferenceBatchEnvelope(missingMarker, ReferenceCompressionState::Flate),
                         ReferencePacketFramingStatus::MissingCompressionMarker,
                         "missing compression marker accepted");
    requireDecodeFailure(inspectReferenceBatchEnvelope(unknownMarker, ReferenceCompressionState::Snappy),
                         ReferencePacketFramingStatus::InvalidCompressionMarker,
                         "unknown compression marker accepted");
    requireDecodeFailure(inspectReferenceBatchEnvelope(snappy, ReferenceCompressionState::Flate),
                         ReferencePacketFramingStatus::CompressionMarkerMismatch,
                         "wrong compression marker accepted");
    requireDecodeFailure(inspectReferenceBatchEnvelope(
                             before, static_cast<ReferenceCompressionState>(99)),
                         ReferencePacketFramingStatus::InvalidCompressionState,
                         "invalid compression state accepted");

    constexpr std::array<std::uint8_t, 1> emptyBefore{{0xfe}};
    constexpr std::array<std::uint8_t, 2> emptyAfter{{0xfe, 0xff}};
    require(inspectReferenceBatchEnvelope(emptyBefore,
                                          ReferenceCompressionState::BeforeNegotiation)
                .value->payload.empty(),
            "empty before-negotiation payload rejected");
    require(inspectReferenceBatchEnvelope(emptyAfter, ReferenceCompressionState::Flate)
                .value->payload.empty(),
            "empty post-negotiation payload rejected");
}

void testPlainBatchDecode() {
    std::array<ReferencePacketView, 3> workspace{};
    auto empty = decodeReferencePlainBatch({}, workspace);
    require(empty.valid() && empty.value->packets.empty() && empty.report.consumed == 0,
            "empty plain batch rejected");

    std::vector<std::uint8_t> body126(126, 0x26);
    std::vector<std::uint8_t> body127(127, 0x27);
    auto packet1 = encodePacket({1, 0, 0});
    auto packet127 = encodePacket({1, 0, 0}, body126);
    auto packet128 = encodePacket({1, 0, 0}, body127);
    require(packet1.size() == 1 && packet127.size() == 127 && packet128.size() == 128,
            "packet length fixtures mismatch");

    std::vector<std::uint8_t> payload;
    appendEntry(payload, packet1);
    appendEntry(payload, packet127);
    appendEntry(payload, packet128);
    auto decoded = decodeReferencePlainBatch(payload, workspace);
    require(decoded.valid() && decoded.report.consumed == payload.size() &&
                decoded.value->packets.data() == workspace.data() &&
                decoded.value->packets.size() == 3,
            "multi-packet batch decode failed");
    require(decoded.value->packets[0].body.empty() &&
                decoded.value->packets[1].body.size() == 126 &&
                decoded.value->packets[2].body.size() == 127,
            "batch body lengths mismatch");
    for (auto const& view : decoded.value->packets) {
        require(view.body.data() >= payload.data() &&
                    view.body.data() <= payload.data() + payload.size(),
                "batch body did not borrow payload");
    }
    std::array<ReferencePacketView, 1> singleWorkspace{};
    std::vector<std::uint8_t> singlePayload;
    appendEntry(singlePayload, packet1);
    require(decodeReferencePlainBatch(singlePayload, singleWorkspace).valid(),
            "single packet batch rejected");

    std::uint8_t sentinelBody = 0x5a;
    auto resetWorkspace = [&] {
        for (auto& view : workspace) {
            view = {{777, 2, 3}, {&sentinelBody, 1}};
        }
    };
    auto expectAtomicFailure = [&](std::span<std::uint8_t const> bad,
                                   ReferencePacketFramingStatus status,
                                   std::string_view message) {
        resetWorkspace();
        auto result = decodeReferencePlainBatch(bad, workspace);
        requireDecodeFailure(result, status, message);
        requireWorkspaceSentinel(workspace, &sentinelBody, message);
    };
    resetWorkspace();
    auto tooSmall = decodeReferencePlainBatch(payload,
        std::span<ReferencePacketView>{workspace}.first(2));
    requireDecodeFailure(tooSmall, ReferencePacketFramingStatus::WorkspaceTooSmall,
                         "small batch workspace accepted");
    requireWorkspaceSentinel(workspace, &sentinelBody, "small workspace changed sentinel");

    constexpr std::array<std::uint8_t, 3> nonCanonicalLength{{0x81, 0x00, 0x01}};
    constexpr std::array<std::uint8_t, 5> unterminatedLength{{0x80, 0x80, 0x80, 0x80, 0x80}};
    constexpr std::array<std::uint8_t, 5> overflowLength{{0xff, 0xff, 0xff, 0xff, 0x10}};
    constexpr std::array<std::uint8_t, 1> zeroLength{{0x00}};
    constexpr std::array<std::uint8_t, 2> truncated{{0x02, 0x01}};
    constexpr std::array<std::uint8_t, 3> overrun{{0x01, 0x01, 0x01}};
    constexpr std::array<std::uint8_t, 2> invalidPacket{{0x01, 0x00}};
    constexpr std::array<std::uint8_t, 3> nonCanonicalPacket{{0x02, 0x81, 0x00}};
    for (auto bad : {std::span<std::uint8_t const>{nonCanonicalLength},
                     std::span<std::uint8_t const>{unterminatedLength},
                     std::span<std::uint8_t const>{overflowLength}}) {
        expectAtomicFailure(bad, ReferencePacketFramingStatus::InvalidVarUInt,
                            "malformed batch length accepted");
    }
    for (auto bad : {std::span<std::uint8_t const>{zeroLength},
                     std::span<std::uint8_t const>{truncated},
                     std::span<std::uint8_t const>{overrun}}) {
        expectAtomicFailure(bad, ReferencePacketFramingStatus::InvalidPacketLength,
                            "invalid batch packet length accepted");
    }
    expectAtomicFailure(invalidPacket, ReferencePacketFramingStatus::InvalidPacketId,
                        "invalid packet in batch accepted");
    expectAtomicFailure(nonCanonicalPacket, ReferencePacketFramingStatus::InvalidVarUInt,
                        "noncanonical packet header in batch accepted");

    constexpr std::size_t count = 900;
    std::vector<std::uint8_t> largePayload;
    largePayload.reserve(count * 2);
    for (std::size_t index = 0; index < count; ++index) {
        appendEntry(largePayload, packet1);
    }
    std::vector<ReferencePacketView> largeWorkspace(count);
    auto large = decodeReferencePlainBatch(largePayload, largeWorkspace);
    require(large.valid() && large.value->packets.size() == count,
            "caller workspace above 812 packets rejected");
}

void testBatchEncode() {
    auto p1 = encodePacket({1, 0, 0});
    auto p193 = encodePacket({193, 1, 2}, std::array<std::uint8_t, 2>{{0xaa, 0xbb}});
    std::array<ReferencePacketBytes, 2> packets{{{p1}, {p193}}};

    for (auto sample : {std::pair{ReferenceCompressionState::BeforeNegotiation,
                                  std::array<std::uint8_t, 2>{{0xfe, 0x00}}},
                        std::pair{ReferenceCompressionState::Flate,
                                  std::array<std::uint8_t, 2>{{0xfe, 0xff}}},
                        std::pair{ReferenceCompressionState::Snappy,
                                  std::array<std::uint8_t, 2>{{0xfe, 0xff}}}}) {
        std::array<std::uint8_t, 32> output{};
        std::array<std::uint8_t, 32> scratch{};
        auto result = encodeReferencePlainBatchEnvelope(sample.first, packets, output, scratch);
        require(result.valid() && result.report.consumed == 0 && result.report.written > 0,
                "batch envelope encode failed");
        require(output[0] == sample.second[0] &&
                    (sample.first == ReferenceCompressionState::BeforeNegotiation ||
                     output[1] == sample.second[1]),
                "batch envelope prefix mismatch");
        require(std::equal(output.begin(), output.begin() + result.report.written,
                           scratch.begin()),
                "batch scratch/output mismatch");
        auto inspected = inspectReferenceBatchEnvelope(
            std::span<std::uint8_t const>{output}.first(result.report.written), sample.first);
        std::array<ReferencePacketView, 2> views{};
        require(inspected.valid() && decodeReferencePlainBatch(inspected.value->payload, views).valid(),
                "encoded batch did not decode");
    }

    std::array<std::uint8_t, 8> exactOutput{};
    std::array<std::uint8_t, 8> exactScratch{};
    auto exact = encodeReferencePlainBatchEnvelope(
        ReferenceCompressionState::BeforeNegotiation, packets, exactOutput, exactScratch);
    require(exact.valid() && exact.report.written == exactOutput.size() &&
                exactOutput == exactScratch,
            "exact-capacity batch buffers failed");

    for (auto state : {ReferenceCompressionState::BeforeNegotiation,
                       ReferenceCompressionState::Flate,
                       ReferenceCompressionState::Snappy}) {
        std::array<std::uint8_t, 2> output{};
        std::array<std::uint8_t, 2> scratch{};
        auto empty = encodeReferencePlainBatchEnvelope(state, {}, output, scratch);
        auto expected = state == ReferenceCompressionState::BeforeNegotiation ? 1u : 2u;
        require(empty.valid() && empty.report.written == expected && output[0] == 0xfe &&
                    (expected == 1 || output[1] == 0xff),
                "empty batch encode mismatch");
    }

    auto expectUnchangedFailure = [&](ReferenceCompressionState state,
                                      std::span<ReferencePacketBytes const> packetSpan,
                                      std::span<std::uint8_t> output,
                                      std::span<std::uint8_t> scratch,
                                      ReferencePacketFramingStatus status,
                                      std::string_view message) {
        std::vector<std::uint8_t> outputBefore(output.begin(), output.end());
        std::vector<std::uint8_t> scratchBefore(scratch.begin(), scratch.end());
        auto result = encodeReferencePlainBatchEnvelope(state, packetSpan, output, scratch);
        requireFailure(result, status, message);
        require(std::equal(output.begin(), output.end(), outputBefore.begin(), outputBefore.end()),
                message);
        require(std::equal(scratch.begin(), scratch.end(), scratchBefore.begin(), scratchBefore.end()),
                message);
    };
    std::array<std::uint8_t, 32> output{};
    std::array<std::uint8_t, 32> scratch{};
    output.fill(0xa5);
    scratch.fill(0x5a);
    expectUnchangedFailure(ReferenceCompressionState::BeforeNegotiation, packets,
                           std::span<std::uint8_t>{output}.first(2), scratch,
                           ReferencePacketFramingStatus::OutputTooSmall,
                           "small batch output accepted");
    expectUnchangedFailure(ReferenceCompressionState::BeforeNegotiation, packets, output,
                           std::span<std::uint8_t>{scratch}.first(2),
                           ReferencePacketFramingStatus::ScratchTooSmall,
                           "small batch scratch accepted");
    expectUnchangedFailure(static_cast<ReferenceCompressionState>(99), packets, output, scratch,
                           ReferencePacketFramingStatus::InvalidCompressionState,
                           "invalid batch compression state accepted");

    std::array<ReferencePacketBytes, 1> emptyPacket{{ReferencePacketBytes{}}};
    expectUnchangedFailure(ReferenceCompressionState::BeforeNegotiation, emptyPacket, output,
                           scratch, ReferencePacketFramingStatus::InvalidPacketLength,
                           "empty raw packet entry accepted");
    constexpr std::array<std::uint8_t, 1> zeroIdPacket{{0x00}};
    std::array<ReferencePacketBytes, 1> zeroIdEntry{{{zeroIdPacket}}};
    expectUnchangedFailure(ReferenceCompressionState::BeforeNegotiation, zeroIdEntry, output,
                           scratch, ReferencePacketFramingStatus::InvalidPacketId,
                           "raw packet with zero ID accepted");
    constexpr std::array<std::uint8_t, 2> nonCanonicalHeader{{0x81, 0x00}};
    std::array<ReferencePacketBytes, 1> nonCanonicalEntry{{{nonCanonicalHeader}}};
    expectUnchangedFailure(ReferenceCompressionState::BeforeNegotiation, nonCanonicalEntry,
                           output, scratch, ReferencePacketFramingStatus::InvalidVarUInt,
                           "raw packet with noncanonical header accepted");

    std::array<std::uint8_t, 64> alias{};
    alias.fill(0x6b);
    expectUnchangedFailure(ReferenceCompressionState::BeforeNegotiation, packets,
                           std::span<std::uint8_t>{alias}.first(32),
                           std::span<std::uint8_t>{alias}.first(32),
                           ReferencePacketFramingStatus::AliasingNotAllowed,
                           "exact output/scratch alias accepted");
    alias.fill(0x6b);
    expectUnchangedFailure(ReferenceCompressionState::BeforeNegotiation, packets,
                           std::span<std::uint8_t>{alias}.first(32),
                           std::span<std::uint8_t>{alias}.subspan(1, 32),
                           ReferencePacketFramingStatus::AliasingNotAllowed,
                           "partial output/scratch alias accepted");

    std::array<std::uint8_t, 32> packetStorage{};
    packetStorage[0] = 1;
    std::array<ReferencePacketBytes, 1> onePacket{{{
        std::span<std::uint8_t const>{packetStorage}.first(1)}}};
    output.fill(0xa5);
    expectUnchangedFailure(ReferenceCompressionState::BeforeNegotiation, onePacket, output,
                           packetStorage,
                           ReferencePacketFramingStatus::AliasingNotAllowed,
                           "exact packet/scratch alias accepted");
    packetStorage.fill(0);
    packetStorage[1] = 1;
    onePacket[0].bytes = std::span<std::uint8_t const>{packetStorage}.subspan(1, 1);
    expectUnchangedFailure(ReferenceCompressionState::BeforeNegotiation, onePacket, output,
                           packetStorage,
                           ReferencePacketFramingStatus::AliasingNotAllowed,
                           "partial packet/scratch alias accepted");

    alignas(ReferencePacketBytes) std::array<std::byte, sizeof(ReferencePacketBytes) + 32>
        descriptorStorage{};
    auto* descriptor = new (descriptorStorage.data()) ReferencePacketBytes{{p1}};
    auto descriptorSpan = std::span<ReferencePacketBytes const>{descriptor, 1};
    auto descriptorScratch = std::span<std::uint8_t>{
        reinterpret_cast<std::uint8_t*>(descriptorStorage.data()), descriptorStorage.size()};
    expectUnchangedFailure(ReferenceCompressionState::BeforeNegotiation, descriptorSpan, output,
                           descriptorScratch,
                           ReferencePacketFramingStatus::AliasingNotAllowed,
                           "descriptor/scratch alias accepted");
    descriptor->~ReferencePacketBytes();

    std::array<std::uint8_t, 32> independentScratch{};
    constexpr std::array<std::uint8_t, 3> expectedOverlap{{0xfe, 0x01, 0x01}};
    for (std::size_t outputOffset : {std::size_t{0}, std::size_t{1}}) {
        std::array<std::uint8_t, 32> overlap{};
        overlap[0] = 1;
        ReferencePacketBytes entry{{overlap.data(), 1}};
        auto result = encodeReferencePlainBatchEnvelope(
            ReferenceCompressionState::BeforeNegotiation, {&entry, 1},
            std::span<std::uint8_t>{overlap}.subspan(outputOffset), independentScratch);
        require(result.valid() && result.report.written == expectedOverlap.size() &&
                    std::equal(expectedOverlap.begin(), expectedOverlap.end(),
                               overlap.begin() + outputOffset),
                "output/input packet overlap with independent scratch failed");
    }
}

void testLayeredKnownAnswers() {
    std::array<std::uint8_t, 4> requestBody{};
    std::array<std::uint8_t, 10> networkBody{};
    std::array<std::uint8_t, 4> playBody{};
    require(encodeRequestNetworkSettingsBody({1001}, requestBody).valid(),
            "layered request body encode failed");
    require(encodeNetworkSettingsBody({0x1234, 1, true, 5, 1.0F}, networkBody).valid(),
            "layered network body encode failed");
    require(encodePlayStatusBody({3}, playBody).valid(),
            "layered play body encode failed");

    auto requestPacket = encodePacket({193, 0, 0}, requestBody);
    auto networkPacket = encodePacket({143, 0, 0}, networkBody);
    auto playPacket = encodePacket({2, 0, 0}, playBody);
    std::array<ReferencePacketBytes, 3> packets{{
        {requestPacket}, {networkPacket}, {playPacket},
    }};
    std::vector<std::uint8_t> output(64, 0);
    std::vector<std::uint8_t> scratch(64, 0);
    auto encoded = encodeReferencePlainBatchEnvelope(
        ReferenceCompressionState::BeforeNegotiation, packets, output, scratch);
    require(encoded.valid(), "layered batch encode failed");
    auto envelope = inspectReferenceBatchEnvelope(
        std::span<std::uint8_t const>{output}.first(encoded.report.written),
        ReferenceCompressionState::BeforeNegotiation);
    require(envelope.valid() && envelope.value->disposition == ReferenceCompressionDisposition::Plain,
            "layered envelope inspect failed");
    std::array<ReferencePacketView, 3> workspace{};
    auto batch = decodeReferencePlainBatch(envelope.value->payload, workspace);
    require(batch.valid() && batch.value->packets.size() == 3,
            "layered batch decode failed");
    require(batch.value->packets[0].header.packetId == 193 &&
                decodeRequestNetworkSettingsBody(batch.value->packets[0].body).value ==
                    RequestNetworkSettingsBody{1001},
            "layered request decode mismatch");
    auto network = decodeNetworkSettingsBody(batch.value->packets[1].body);
    require(batch.value->packets[1].header.packetId == 143 && network.valid() &&
                network.value == NetworkSettingsBody{0x1234, 1, true, 5, 1.0F},
            "layered network decode mismatch");
    require(batch.value->packets[2].header.packetId == 2 &&
                decodePlayStatusBody(batch.value->packets[2].body).value == PlayStatusBody{3},
            "layered play decode mismatch");
}

void testRuntimeAndEvidenceIsolation() {
    ProtocolRegistry registry;
    require(kReferenceBootstrapContracts.size() == 5 &&
                kP1001BootstrapRequirements.size() == 13,
            "framing changed reference body counts");
    require(!registry.isEnabled(1001), "framing enabled p1001");
    require(!registry.isEnabled(2168), "framing enabled p2168");
    require(kAdapterContracts.empty(), "framing populated adapter table");
    require(kP1001Target.identityEvidence == EvidenceState::ReferenceOnly,
            "framing promoted target evidence");
    for (auto const& requirement : kP1001BootstrapRequirements) {
        require(requirement.packetIdEvidence == EvidenceState::ReferenceOnly &&
                    requirement.schemaEvidence == EvidenceState::ReferenceOnly,
                "framing promoted bootstrap evidence");
    }
    require(kRequiredBootstrapGates[3] == BootstrapGateKind::GoldenRoundTrip &&
                kRequiredBootstrapGates[4] == BootstrapGateKind::RequiredCoverage,
            "framing changed required gates");
}

} // namespace

void runReferencePacketFramingTests() {
    testSourceAndTypeIsolation();
    testPacketFraming();
    testEnvelopeInspection();
    testPlainBatchDecode();
    testBatchEncode();
    testLayeredKnownAnswers();
    testRuntimeAndEvidenceIsolation();
}

} // namespace magicstar::tests
