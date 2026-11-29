#pragma once

#include "MagicStar/PacketAdapters/Common/AdapterContract.h"
#include "MagicStar/PacketAdapters/Common/BootstrapContracts.h"
#include "MagicStar/PacketAdapters/Common/FixtureEnvelope.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <string>
#include <string_view>

namespace magicstar::packet_adapters {

enum class SchemaScope : std::uint8_t {
    TopLevelOnly,
};

enum class SchemaWireType : std::uint8_t {
    Bool8,
    UInt8,
    Int8,
    UInt16LittleEndian,
    UInt32LittleEndian,
    UInt64LittleEndian,
    Int32LittleEndian,
    Int64LittleEndian,
    Float32LittleEndian,
    Float64LittleEndian,
    VarUInt32,
    VarUInt64,
    VarInt32,
    VarInt64,
    ZigZag32,
    ZigZag64,
    VarUIntLengthBytes,
    VarUIntLengthUtf8,
    Uuid128,
    LittleEndianNbt,
    NestedSchema,
    UInt16BigEndian,
    UInt32BigEndian,
    UInt64BigEndian,
    Int16LittleEndian,
    Int16BigEndian,
    Int32BigEndian,
    Int64BigEndian,
    Float32BigEndian,
    Float64BigEndian,
    NetworkLittleEndianNbt,
};

enum class FieldCardinality : std::uint8_t {
    Required,
    Optional,
    Repeated,
};

struct SchemaProvenance {
    std::string_view sourceId{};
    std::string_view sourceRevision{};
};

struct SchemaFieldDescriptor {
    std::uint16_t ordinal{};
    SchemaWireType wireType{};
    FieldCardinality cardinality{};
    std::string_view conditionTag{};
    std::string_view nestedSchemaTag{};
    std::string_view enumDomainTag{};
};

struct P1001SchemaDescriptor {
    std::uint16_t formatVersion{};
    SchemaScope scope{};
    BootstrapTarget target{};
    BootstrapRequirement requirement{};
    ProtocolId protocol{};
    PacketDirection direction{};
    PacketId clientWirePacketId{};
    SchemaProvenance provenance{};
    std::span<SchemaFieldDescriptor const> fields{};
};

enum class SchemaFingerprintStatus : std::uint8_t {
    Valid,
    InvalidFormatVersion,
    InvalidScope,
    InvalidTarget,
    InvalidRequirementEvidence,
    NonCanonicalRequirement,
    InvalidProtocol,
    InvalidDirection,
    InvalidWirePacketId,
    MissingProvenance,
    InvalidProvenance,
    MissingFields,
    TooManyFields,
    InvalidFieldOrdinal,
    DuplicateFieldOrdinal,
    NonCanonicalFieldOrder,
    InvalidWireType,
    InvalidCardinality,
    InvalidFieldTag,
    InvalidNestedSchemaTag,
    OutputTooSmall,
    InternalError,
};

inline constexpr std::uint16_t kSchemaFingerprintFormatVersion = 1;
inline constexpr std::size_t kMaxSchemaFields = 256;
inline constexpr std::size_t kMaxSchemaTagBytes = 64;
inline constexpr std::size_t kMaxSchemaProvenanceBytes = 128;
inline constexpr std::size_t kNoSchemaFieldIndex = std::numeric_limits<std::size_t>::max();

// v1 has an exact seven-byte target version. Each bounded string also carries a
// u16 length.
inline constexpr std::size_t kSchemaCanonicalFixedBytes =
    4 + 2 + 1 + 1 + 2 + 7 + 4 + 4 + 1 + 4 + 1 + 4 + 1 + 4 + 4 + 4 + 1 + 1 + 2 +
    kMaxSchemaProvenanceBytes + 2 + kMaxSchemaProvenanceBytes + 2;
inline constexpr std::size_t kSchemaCanonicalFieldBytes = 2 + 1 + 1 + (2 + kMaxSchemaTagBytes) * 3;
inline constexpr std::size_t kMaxSchemaCanonicalBytes =
    kSchemaCanonicalFixedBytes + kMaxSchemaFields * kSchemaCanonicalFieldBytes;

struct SchemaEncodingReport {
    SchemaFingerprintStatus status{SchemaFingerprintStatus::InternalError};
    std::size_t fieldIndex{kNoSchemaFieldIndex};
    std::size_t byteCount{};

    [[nodiscard]] constexpr bool valid() const noexcept {
        return status == SchemaFingerprintStatus::Valid;
    }
};

struct SchemaFingerprintResult {
    SchemaEncodingReport report{};
    EvidenceState evidence{EvidenceState::Missing};
    std::array<char, 64> digestHex{};

    [[nodiscard]] std::string_view digest() const noexcept {
        if (!report.valid() || evidence != EvidenceState::ReferenceOnly) {
            return {};
        }
        return {digestHex.data(), digestHex.size()};
    }

    [[nodiscard]] bool valid() const noexcept {
        return detail::validLowerHex(digest());
    }
};

namespace schema_fingerprint_detail {

[[nodiscard]] constexpr bool stableCode(SchemaScope value, std::uint8_t& code) noexcept {
    switch (value) {
    case SchemaScope::TopLevelOnly:
        code = 1;
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool stableCode(PacketDirection value, std::uint8_t& code) noexcept {
    switch (value) {
    case PacketDirection::ClientToServer:
        code = 1;
        return true;
    case PacketDirection::ServerToClient:
        code = 2;
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool stableCode(TargetRelease value, std::uint8_t& code) noexcept {
    switch (value) {
    case TargetRelease::Minecraft1_26_30:
        code = 1;
        return true;
    case TargetRelease::Minecraft1_26_40:
        code = 2;
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool stableCode(EvidenceState value, std::uint8_t& code) noexcept {
    switch (value) {
    case EvidenceState::Missing:
        code = 0;
        return true;
    case EvidenceState::ReferenceOnly:
        code = 1;
        return true;
    case EvidenceState::Verified:
        code = 2;
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool stableCode(FieldCardinality value, std::uint8_t& code) noexcept {
    switch (value) {
    case FieldCardinality::Required:
        code = 1;
        return true;
    case FieldCardinality::Optional:
        code = 2;
        return true;
    case FieldCardinality::Repeated:
        code = 3;
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool stableCode(SchemaWireType value, std::uint8_t& code) noexcept {
    switch (value) {
    case SchemaWireType::Bool8:
        code = 1;
        return true;
    case SchemaWireType::UInt8:
        code = 2;
        return true;
    case SchemaWireType::Int8:
        code = 3;
        return true;
    case SchemaWireType::UInt16LittleEndian:
        code = 4;
        return true;
    case SchemaWireType::UInt32LittleEndian:
        code = 5;
        return true;
    case SchemaWireType::UInt64LittleEndian:
        code = 6;
        return true;
    case SchemaWireType::Int32LittleEndian:
        code = 7;
        return true;
    case SchemaWireType::Int64LittleEndian:
        code = 8;
        return true;
    case SchemaWireType::Float32LittleEndian:
        code = 9;
        return true;
    case SchemaWireType::Float64LittleEndian:
        code = 10;
        return true;
    case SchemaWireType::VarUInt32:
        code = 11;
        return true;
    case SchemaWireType::VarUInt64:
        code = 12;
        return true;
    case SchemaWireType::VarInt32:
        code = 13;
        return true;
    case SchemaWireType::VarInt64:
        code = 14;
        return true;
    case SchemaWireType::ZigZag32:
        code = 15;
        return true;
    case SchemaWireType::ZigZag64:
        code = 16;
        return true;
    case SchemaWireType::VarUIntLengthBytes:
        code = 17;
        return true;
    case SchemaWireType::VarUIntLengthUtf8:
        code = 18;
        return true;
    case SchemaWireType::Uuid128:
        code = 19;
        return true;
    case SchemaWireType::LittleEndianNbt:
        code = 20;
        return true;
    case SchemaWireType::NestedSchema:
        code = 21;
        return true;
    case SchemaWireType::UInt16BigEndian:
        code = 22;
        return true;
    case SchemaWireType::UInt32BigEndian:
        code = 23;
        return true;
    case SchemaWireType::UInt64BigEndian:
        code = 24;
        return true;
    case SchemaWireType::Int16LittleEndian:
        code = 25;
        return true;
    case SchemaWireType::Int16BigEndian:
        code = 26;
        return true;
    case SchemaWireType::Int32BigEndian:
        code = 27;
        return true;
    case SchemaWireType::Int64BigEndian:
        code = 28;
        return true;
    case SchemaWireType::Float32BigEndian:
        code = 29;
        return true;
    case SchemaWireType::Float64BigEndian:
        code = 30;
        return true;
    case SchemaWireType::NetworkLittleEndianNbt:
        code = 31;
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool validToken(std::string_view value, bool allowEmpty) noexcept {
    if (value.empty()) {
        return allowEmpty;
    }
    auto first = value.front();
    if (!((first >= 'a' && first <= 'z') || (first >= '0' && first <= '9'))) {
        return false;
    }
    for (char character : value) {
        if (!((character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') ||
              character == '.' || character == '_' || character == '/' || character == '-')) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] constexpr bool isCanonicalRequirement(BootstrapRequirement const& value) noexcept {
    for (auto const& canonical : kP1001BootstrapRequirements) {
        if (value.key == canonical.key) {
            return true;
        }
    }
    return false;
}

class Writer {
  public:
    constexpr explicit Writer(std::span<std::uint8_t> output) noexcept : output_(output) {}

    constexpr void u8(std::uint8_t value) noexcept { output_[position_++] = value; }

    constexpr void u16(std::uint16_t value) noexcept {
        u8(static_cast<std::uint8_t>(value >> 8));
        u8(static_cast<std::uint8_t>(value));
    }

    constexpr void u32(std::uint32_t value) noexcept {
        u8(static_cast<std::uint8_t>(value >> 24));
        u8(static_cast<std::uint8_t>(value >> 16));
        u8(static_cast<std::uint8_t>(value >> 8));
        u8(static_cast<std::uint8_t>(value));
    }

    constexpr void text(std::string_view value) noexcept {
        u16(static_cast<std::uint16_t>(value.size()));
        for (char character : value) {
            u8(static_cast<std::uint8_t>(character));
        }
    }

    [[nodiscard]] constexpr std::size_t size() const noexcept { return position_; }

  private:
    std::span<std::uint8_t> output_;
    std::size_t position_{};
};

} // namespace schema_fingerprint_detail

[[nodiscard]] inline SchemaEncodingReport
encodeCanonicalSchema(P1001SchemaDescriptor const& descriptor,
                      std::span<std::uint8_t> output) noexcept {
    using namespace schema_fingerprint_detail;
    auto failure = [](SchemaFingerprintStatus status,
                      std::size_t fieldIndex = kNoSchemaFieldIndex) {
        return SchemaEncodingReport{status, fieldIndex, 0};
    };

    try {
        if (descriptor.formatVersion != kSchemaFingerprintFormatVersion) {
            return failure(SchemaFingerprintStatus::InvalidFormatVersion);
        }
        std::uint8_t scopeCode{};
        if (!stableCode(descriptor.scope, scopeCode)) {
            return failure(SchemaFingerprintStatus::InvalidScope);
        }
        std::uint8_t targetReleaseCode{};
        std::uint8_t targetEvidenceCode{};
        if (!stableCode(descriptor.target.release, targetReleaseCode) ||
            !stableCode(descriptor.target.identityEvidence, targetEvidenceCode) ||
            descriptor.target != kP1001Target) {
            return failure(SchemaFingerprintStatus::InvalidTarget);
        }
        std::uint8_t packetEvidenceCode{};
        std::uint8_t schemaEvidenceCode{};
        if (!stableCode(descriptor.requirement.packetIdEvidence, packetEvidenceCode) ||
            !stableCode(descriptor.requirement.schemaEvidence, schemaEvidenceCode) ||
            descriptor.requirement.packetIdEvidence != EvidenceState::ReferenceOnly ||
            descriptor.requirement.schemaEvidence != EvidenceState::ReferenceOnly) {
            return failure(SchemaFingerprintStatus::InvalidRequirementEvidence);
        }
        if (!isCanonicalRequirement(descriptor.requirement)) {
            return failure(SchemaFingerprintStatus::NonCanonicalRequirement);
        }
        if (descriptor.protocol != kP1001Protocol) {
            return failure(SchemaFingerprintStatus::InvalidProtocol);
        }
        std::uint8_t directionCode{};
        std::uint8_t requirementDirectionCode{};
        if (!stableCode(descriptor.direction, directionCode) ||
            !stableCode(descriptor.requirement.key.direction, requirementDirectionCode) ||
            descriptor.direction != descriptor.requirement.key.direction) {
            return failure(SchemaFingerprintStatus::InvalidDirection);
        }
        if (descriptor.clientWirePacketId == 0 ||
            (descriptor.direction == PacketDirection::ClientToServer &&
             descriptor.clientWirePacketId != descriptor.requirement.key.sourcePacketId)) {
            return failure(SchemaFingerprintStatus::InvalidWirePacketId);
        }
        if (descriptor.provenance.sourceId.empty() ||
            descriptor.provenance.sourceRevision.empty()) {
            return failure(SchemaFingerprintStatus::MissingProvenance);
        }
        if (descriptor.provenance.sourceId.size() > kMaxSchemaProvenanceBytes ||
            descriptor.provenance.sourceRevision.size() > kMaxSchemaProvenanceBytes ||
            !validToken(descriptor.provenance.sourceId, false) ||
            !validToken(descriptor.provenance.sourceRevision, false) ||
            detail::containsForbiddenMetadataMarker(descriptor.provenance.sourceId) ||
            detail::containsForbiddenMetadataMarker(descriptor.provenance.sourceRevision)) {
            return failure(SchemaFingerprintStatus::InvalidProvenance);
        }
        if (descriptor.fields.empty()) {
            return failure(SchemaFingerprintStatus::MissingFields);
        }
        if (descriptor.fields.size() > kMaxSchemaFields) {
            return failure(SchemaFingerprintStatus::TooManyFields);
        }

        std::size_t required = kSchemaCanonicalFixedBytes - 2 * kMaxSchemaProvenanceBytes +
                               descriptor.provenance.sourceId.size() +
                               descriptor.provenance.sourceRevision.size();
        std::uint16_t previousOrdinal{};
        for (std::size_t index = 0; index < descriptor.fields.size(); ++index) {
            auto const& field = descriptor.fields[index];
            if (field.ordinal == 0) {
                return failure(SchemaFingerprintStatus::InvalidFieldOrdinal, index);
            }
            if (field.ordinal == previousOrdinal) {
                return failure(SchemaFingerprintStatus::DuplicateFieldOrdinal, index);
            }
            if (field.ordinal < previousOrdinal) {
                return failure(SchemaFingerprintStatus::NonCanonicalFieldOrder, index);
            }
            previousOrdinal = field.ordinal;
            std::uint8_t ignored{};
            if (!stableCode(field.wireType, ignored)) {
                return failure(SchemaFingerprintStatus::InvalidWireType, index);
            }
            if (!stableCode(field.cardinality, ignored)) {
                return failure(SchemaFingerprintStatus::InvalidCardinality, index);
            }
            for (auto tag : {field.conditionTag, field.nestedSchemaTag, field.enumDomainTag}) {
                if (tag.size() > kMaxSchemaTagBytes || !validToken(tag, true) ||
                    detail::containsForbiddenMetadataMarker(tag)) {
                    return failure(SchemaFingerprintStatus::InvalidFieldTag, index);
                }
            }
            auto nested = field.wireType == SchemaWireType::NestedSchema;
            if (nested != !field.nestedSchemaTag.empty()) {
                return failure(SchemaFingerprintStatus::InvalidNestedSchemaTag, index);
            }
            required += 2 + 1 + 1 + 2 + field.conditionTag.size() + 2 +
                        field.nestedSchemaTag.size() + 2 + field.enumDomainTag.size();
        }
        if (required > kMaxSchemaCanonicalBytes) {
            return failure(SchemaFingerprintStatus::InternalError);
        }
        if (output.size() < required) {
            return failure(SchemaFingerprintStatus::OutputTooSmall);
        }

        Writer writer{output.first(required)};
        for (auto byte : std::array<std::uint8_t, 4>{'M', 'S', 'F', 'P'}) {
            writer.u8(byte);
        }
        writer.u16(descriptor.formatVersion);
        writer.u8(scopeCode);
        writer.u8(targetReleaseCode);
        writer.text(descriptor.target.gameVersion);
        writer.u32(static_cast<std::uint32_t>(descriptor.target.protocol.value()));
        writer.u32(static_cast<std::uint32_t>(descriptor.target.canonicalProtocol));
        writer.u8(targetEvidenceCode);
        writer.u32(static_cast<std::uint32_t>(descriptor.protocol));
        writer.u8(directionCode);
        writer.u32(descriptor.clientWirePacketId);
        writer.u8(requirementDirectionCode);
        writer.u32(static_cast<std::uint32_t>(descriptor.requirement.key.protocols.source));
        writer.u32(static_cast<std::uint32_t>(descriptor.requirement.key.protocols.target));
        writer.u32(descriptor.requirement.key.sourcePacketId);
        writer.u8(packetEvidenceCode);
        writer.u8(schemaEvidenceCode);
        writer.text(descriptor.provenance.sourceId);
        writer.text(descriptor.provenance.sourceRevision);
        writer.u16(static_cast<std::uint16_t>(descriptor.fields.size()));
        for (auto const& field : descriptor.fields) {
            std::uint8_t wireCode{};
            std::uint8_t cardinalityCode{};
            (void)stableCode(field.wireType, wireCode);
            (void)stableCode(field.cardinality, cardinalityCode);
            writer.u16(field.ordinal);
            writer.u8(wireCode);
            writer.u8(cardinalityCode);
            writer.text(field.conditionTag);
            writer.text(field.nestedSchemaTag);
            writer.text(field.enumDomainTag);
        }
        if (writer.size() != required) {
            return failure(SchemaFingerprintStatus::InternalError);
        }
        return {SchemaFingerprintStatus::Valid, kNoSchemaFieldIndex, required};
    } catch (...) {
        return failure(SchemaFingerprintStatus::InternalError);
    }
}

[[nodiscard]] inline SchemaFingerprintResult
fingerprintSchema(P1001SchemaDescriptor const& descriptor) noexcept {
    SchemaFingerprintResult result;
    try {
        std::array<std::uint8_t, kMaxSchemaCanonicalBytes> canonical{};
        result.report = encodeCanonicalSchema(descriptor, canonical);
        if (!result.report.valid()) {
            result.report.byteCount = 0;
            result.evidence = EvidenceState::Missing;
            return result;
        }
        auto const digest =
            sha256Hex(std::span<std::uint8_t const>{canonical}.first(result.report.byteCount));
        if (!detail::validLowerHex(digest)) {
            result.report = {SchemaFingerprintStatus::InternalError, kNoSchemaFieldIndex, 0};
            return result;
        }
        for (std::size_t index = 0; index < result.digestHex.size(); ++index) {
            result.digestHex[index] = digest[index];
        }
        result.evidence = EvidenceState::ReferenceOnly;
        return result;
    } catch (...) {
        result.report = {SchemaFingerprintStatus::InternalError, kNoSchemaFieldIndex, 0};
        result.evidence = EvidenceState::Missing;
        return result;
    }
}

} // namespace magicstar::packet_adapters
