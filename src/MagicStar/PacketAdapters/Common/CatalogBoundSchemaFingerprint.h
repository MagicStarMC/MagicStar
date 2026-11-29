#pragma once

#include "MagicStar/PacketAdapters/Common/ReferencePacketCatalog.h"
#include "MagicStar/PacketAdapters/Common/SchemaFingerprint.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace magicstar::packet_adapters {

struct CatalogBoundSchemaDescriptor {
    std::uint16_t formatVersion{};
    P1001SchemaDescriptor schema{};
};

enum class CatalogBoundSchemaFingerprintStatus : std::uint8_t {
    Valid,
    InvalidFormatVersion,
    InvalidSchemaV1,
    InvalidCatalog,
    MissingCatalogEntry,
    CatalogIdentityMismatch,
    OutputTooSmall,
    InternalError,
};

enum class CatalogBoundSchemaTrust : std::uint8_t {
    ReferenceOnly,
};

inline constexpr std::uint16_t kCatalogBoundSchemaFingerprintFormatVersion = 2;
inline constexpr std::size_t kMaxCatalogPacketSymbolBytes = 28;
inline constexpr std::size_t kCatalogBoundSchemaCanonicalOverhead = 144;
inline constexpr std::size_t kMaxCatalogBoundSchemaCanonicalBytes =
    kCatalogBoundSchemaCanonicalOverhead + kMaxSchemaCanonicalBytes;

struct CatalogBoundSchemaEncodingReport {
    CatalogBoundSchemaFingerprintStatus status{
        CatalogBoundSchemaFingerprintStatus::InternalError};
    SchemaEncodingReport schemaReport{};
    std::size_t byteCount{};

    [[nodiscard]] constexpr bool valid() const noexcept {
        return status == CatalogBoundSchemaFingerprintStatus::Valid && schemaReport.valid();
    }
};

struct CatalogBoundSchemaFingerprintResult {
    CatalogBoundSchemaEncodingReport report{};
    std::optional<CatalogBoundSchemaTrust> trust{};
    std::array<char, 64> digestHex{};

    [[nodiscard]] std::string_view digest() const noexcept {
        if (!report.valid() || trust != CatalogBoundSchemaTrust::ReferenceOnly) {
            return {};
        }
        return {digestHex.data(), digestHex.size()};
    }

    [[nodiscard]] bool valid() const noexcept {
        auto value = digest();
        if (value.size() != digestHex.size()) {
            return false;
        }
        for (char character : value) {
            if (!((character >= '0' && character <= '9') ||
                  (character >= 'a' && character <= 'f'))) {
                return false;
            }
        }
        return true;
    }
};

namespace catalog_bound_schema_fingerprint_detail {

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

    constexpr void bytes(std::span<std::uint8_t const> value) noexcept {
        for (auto byte : value) {
            u8(byte);
        }
    }

    [[nodiscard]] constexpr std::size_t size() const noexcept { return position_; }

private:
    std::span<std::uint8_t> output_;
    std::size_t position_{};
};

[[nodiscard]] constexpr bool directionCode(PacketDirection direction,
                                           std::uint8_t& code) noexcept {
    switch (direction) {
    case PacketDirection::ClientToServer:
        code = 1;
        return true;
    case PacketDirection::ServerToClient:
        code = 2;
        return true;
    }
    return false;
}

[[nodiscard]] constexpr bool revisionKindCode(ReferenceCatalogRevisionKind kind,
                                              std::uint8_t& code) noexcept {
    switch (kind) {
    case ReferenceCatalogRevisionKind::GitCommit:
        code = 1;
        return true;
    }
    return false;
}

} // namespace catalog_bound_schema_fingerprint_detail

[[nodiscard]] inline CatalogBoundSchemaEncodingReport encodeCanonicalCatalogBoundSchema(
    CatalogBoundSchemaDescriptor const& descriptor,
    std::span<std::uint8_t> output
) noexcept {
    using namespace catalog_bound_schema_fingerprint_detail;
    auto failure = [](CatalogBoundSchemaFingerprintStatus status,
                      SchemaEncodingReport schemaReport = {}) {
        return CatalogBoundSchemaEncodingReport{status, schemaReport, 0};
    };

    try {
        if (descriptor.formatVersion != kCatalogBoundSchemaFingerprintFormatVersion) {
            return failure(CatalogBoundSchemaFingerprintStatus::InvalidFormatVersion);
        }

        std::array<std::uint8_t, kMaxSchemaCanonicalBytes> inner{};
        auto const schemaReport = encodeCanonicalSchema(descriptor.schema, inner);
        if (!schemaReport.valid()) {
            return failure(CatalogBoundSchemaFingerprintStatus::InvalidSchemaV1, schemaReport);
        }

        auto const& catalog = kP1001ReferencePacketCatalog;
        if (!catalog.valid()) {
            return failure(CatalogBoundSchemaFingerprintStatus::InvalidCatalog, schemaReport);
        }
        auto const byRequirement = catalog.findByRequirement(descriptor.schema.requirement.key);
        auto const byWire = catalog.findByWirePacket(descriptor.schema.direction,
                                                     descriptor.schema.clientWirePacketId);
        if (!byRequirement.has_value() || !byWire.has_value()) {
            return failure(CatalogBoundSchemaFingerprintStatus::MissingCatalogEntry, schemaReport);
        }
        if (byRequirement.value() != byWire.value() ||
            byRequirement->status != ReferenceCatalogStatus::ReferenceOnly) {
            return failure(CatalogBoundSchemaFingerprintStatus::CatalogIdentityMismatch,
                           schemaReport);
        }

        auto const& source = catalog.source();
        std::uint8_t revisionCode{};
        std::uint8_t packetDirectionCode{};
        if (!revisionKindCode(source.revisionKind, revisionCode) ||
            !directionCode(descriptor.schema.direction, packetDirectionCode) ||
            source.catalogId.size() > UINT16_MAX || source.revision.size() > UINT16_MAX ||
            byRequirement->upstreamPacketSymbol.size() > kMaxCatalogPacketSymbolBytes) {
            return failure(CatalogBoundSchemaFingerprintStatus::InternalError, schemaReport);
        }

        auto const required = 4 + 2 + 4 + 2 + source.catalogId.size() + 1 + 2 +
                              source.revision.size() + 2 +
                              byRequirement->upstreamPacketSymbol.size() + 1 + 4 + 4 + 4 + 4 +
                              4 + schemaReport.byteCount;
        if (required > kMaxCatalogBoundSchemaCanonicalBytes) {
            return failure(CatalogBoundSchemaFingerprintStatus::InternalError, schemaReport);
        }
        if (output.size() < required) {
            return failure(CatalogBoundSchemaFingerprintStatus::OutputTooSmall, schemaReport);
        }

        std::array<std::uint8_t, kMaxCatalogBoundSchemaCanonicalBytes> canonical{};
        Writer writer{std::span<std::uint8_t>{canonical}.first(required)};
        for (auto byte : std::array<std::uint8_t, 4>{'M', 'S', 'C', 'B'}) {
            writer.u8(byte);
        }
        writer.u16(descriptor.formatVersion);
        writer.u32(source.catalogFormat);
        writer.text(source.catalogId);
        writer.u8(revisionCode);
        writer.text(source.revision);
        writer.text(byRequirement->upstreamPacketSymbol);
        writer.u8(packetDirectionCode);
        writer.u32(static_cast<std::uint32_t>(descriptor.schema.requirement.key.protocols.source));
        writer.u32(static_cast<std::uint32_t>(descriptor.schema.requirement.key.protocols.target));
        writer.u32(descriptor.schema.requirement.key.sourcePacketId);
        writer.u32(descriptor.schema.clientWirePacketId);
        writer.u32(static_cast<std::uint32_t>(schemaReport.byteCount));
        writer.bytes(std::span<std::uint8_t const>{inner}.first(schemaReport.byteCount));
        if (writer.size() != required) {
            return failure(CatalogBoundSchemaFingerprintStatus::InternalError, schemaReport);
        }
        std::copy_n(canonical.begin(), required, output.begin());
        return {CatalogBoundSchemaFingerprintStatus::Valid, schemaReport, required};
    } catch (...) {
        return failure(CatalogBoundSchemaFingerprintStatus::InternalError);
    }
}

[[nodiscard]] inline CatalogBoundSchemaFingerprintResult fingerprintCatalogBoundSchema(
    CatalogBoundSchemaDescriptor const& descriptor
) noexcept {
    CatalogBoundSchemaFingerprintResult result;
    try {
        std::array<std::uint8_t, kMaxCatalogBoundSchemaCanonicalBytes> canonical{};
        result.report = encodeCanonicalCatalogBoundSchema(descriptor, canonical);
        if (!result.report.valid()) {
            result.report.byteCount = 0;
            return result;
        }
        auto const digest =
            sha256Hex(std::span<std::uint8_t const>{canonical}.first(result.report.byteCount));
        if (digest.size() != result.digestHex.size()) {
            result.report = {CatalogBoundSchemaFingerprintStatus::InternalError, {}, 0};
            return result;
        }
        for (std::size_t index = 0; index < result.digestHex.size(); ++index) {
            result.digestHex[index] = digest[index];
        }
        result.trust = CatalogBoundSchemaTrust::ReferenceOnly;
        if (!result.valid()) {
            result = {};
        }
        return result;
    } catch (...) {
        result = {};
        return result;
    }
}

static_assert(kP1001ReferencePacketCatalogSource.catalogId.size() == 38);
static_assert(kP1001ReferencePacketCatalogSource.revision.size() == 40);
static_assert(kP1001ReferencePacketCatalogEntries[1].upstreamPacketSymbol.size() ==
              kMaxCatalogPacketSymbolBytes);
static_assert(kCatalogBoundSchemaCanonicalOverhead == 144);
static_assert(kMaxSchemaCanonicalBytes == 52024);
static_assert(kMaxCatalogBoundSchemaCanonicalBytes == 52168);

} // namespace magicstar::packet_adapters
