#pragma once

#include "MagicStar/PacketAdapters/P1001/P1001StartGameAdapter.h"
#include "MagicStar/PacketAdapters/P2225/P2225StartGameReader.h"

namespace magicstar::packet_adapters {

struct P2225StartGameRegistryFields {
    std::uint64_t checksum = 0;
    std::uint32_t blockProperties = 0;
    bool hashes = false;
};
inline constexpr std::uint64_t kP1001BlockStateChecksum = 17428865979533043624ULL;

namespace detail {
class P1001StartGameProjection {
public:
    static constexpr bool allows_nil_rule = false;

    explicit P1001StartGameProjection(std::string_view body) : body_(body) {
        converted_.reserve(body.size());
    }

    template <class Member, class Value>
    void Field(Member StartGameSnapshot::*, const Value&) {}

    void Field(std::int32_t StartGameSnapshot::* member, std::int32_t value) {
        if (member == &StartGameSnapshot::editor_world_type || member == &StartGameSnapshot::education_offer) {
            unsupported_world_ |= value != 0;
        }
    }

    void Field(bool StartGameSnapshot::* member, bool value) {
        if (member == &StartGameSnapshot::created_in_editor || member == &StartGameSnapshot::exported_from_editor ||
            member == &StartGameSnapshot::education_features_enabled) {
            unsupported_world_ |= value;
        }
        if (member == &StartGameSnapshot::hashes) registry_.hashes = value;
    }

    void Field(std::uint8_t StartGameSnapshot::* member, std::uint8_t value) {
        if (member == &StartGameSnapshot::editor_migration) unsupported_world_ |= value != 0;
        if (member == &StartGameSnapshot::player_permissions) invalid_body_ |= value > 3;
        if (member == &StartGameSnapshot::chat_restriction) invalid_body_ |= value > 2;
    }

    void Field(std::uint64_t StartGameSnapshot::* member, std::uint64_t value) {
        if (member == &StartGameSnapshot::checksum) registry_.checksum = value;
    }

    void Rule(std::string_view, bool, const decltype(StartGameRule::value)&) {}
    void Experiment(std::string_view, bool) {}

    bool BlockDefinition(StartGameCursor& cursor, std::string_view) {
        ReadLegacyNetworkNbtCompound(cursor);
        return true;
    }

    bool PlayerProperties(StartGameCursor& cursor) {
        ReadLegacyNetworkNbtCompound(cursor);
        return true;
    }

    void JoinInformation(StartGameCursor& cursor) { ReadLegacyStartGameJoinInformation(cursor); }

    bool Migration(std::size_t begin, std::size_t end) {
        if (!CopyThrough(begin)) return false;
        copied_ = end;
        return true;
    }

    bool IntegerRule(std::size_t begin, std::size_t end, std::uint32_t bits) {
        std::string encoded;
        wire::appendVarUInt32(encoded, bits);
        return Replace(begin, end, encoded);
    }

    bool Permission(std::size_t begin, std::size_t end, std::uint8_t value) {
        const char encoded = static_cast<char>(value << 1);
        return Replace(begin, end, std::string_view(&encoded, 1));
    }

    bool BlockList(std::size_t begin, std::size_t end, std::uint32_t count) {
        registry_.blockProperties = count;
        return Replace(begin, end, std::string_view("\0", 1));
    }

    bool Checksum(std::size_t begin, std::size_t end) {
        std::array<char, 8> encoded{};
        for (unsigned index = 0; index < encoded.size(); ++index) {
            encoded[index] = static_cast<char>(kP1001BlockStateChecksum >> (8 * index));
        }
        return Replace(begin, end, std::string_view(encoded.data(), encoded.size()));
    }

    bool GenerationAndLogging(std::size_t generation, const StartGameCursor& cursor) {
        const auto logging = cursor.offset();
        if (!CopyThrough(logging)) return false;
        if (cursor.valid()) converted_[converted_.size() - (logging - generation)] = '\0';
        if (converted_.size() == kStartGameBodyBudget) return false;
        converted_.push_back('\0'); // The old schema retains the Education chat logging field.
        return true;
    }

    StartGameConversionStatus Finish(std::string& output, P2225StartGameRegistryFields& registry) {
        using Status = StartGameConversionStatus;
        if (invalid_body_) return Status::InvalidCanonicalBody;
        if (unsupported_world_) return Status::UnsupportedWorld;
        if (!registry_.hashes) return Status::UnsupportedPalette;
        if (!CopyThrough(body_.size())) return Status::CapacityExceeded;
        output.swap(converted_);
        registry = registry_;
        return Status::Converted;
    }

private:
    // Keep edits in wire order. An earlier expansion can exhaust the budget
    // before a later malformed field or target policy has been read.
    bool CopyThrough(std::size_t end) {
        const auto length = end - copied_;
        if (length > kStartGameBodyBudget - converted_.size()) return false;
        converted_.append(body_.substr(copied_, length));
        copied_ = end;
        return true;
    }

    bool Replace(std::size_t begin, std::size_t end, std::string_view bytes) {
        if (!CopyThrough(begin) || bytes.size() > kStartGameBodyBudget - converted_.size()) {
            return false;
        }
        converted_.append(bytes);
        copied_ = end;
        return true;
    }

    std::string_view body_;
    std::string converted_;
    std::size_t copied_ = 0;
    P2225StartGameRegistryFields registry_;
    bool unsupported_world_ = false;
    bool invalid_body_ = false;
};
} // namespace detail

// Registry output describes the source; target metadata comes from the exact native1001 oracle.
[[nodiscard]] inline StartGameConversionStatus convertP2225StartGameToP1001(
    std::string_view body, std::string& output, P2225StartGameRegistryFields& registry
) {
    using Status = StartGameConversionStatus;
    if (body.size() > kStartGameBodyBudget) return Status::CapacityExceeded;
    detail::StartGameCursor cursor(body);
    detail::P1001StartGameProjection projection(body);
    const auto status = detail::Visit2225StartGameThroughJoin(cursor, projection);
    if (status != Status::Converted) return status;
    if (!detail::VisitComplete2225StartGameTelemetry(cursor, projection))
        return Status::InvalidCanonicalBody;
    return projection.Finish(output, registry);
}

} // namespace magicstar::packet_adapters
