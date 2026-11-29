#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

enum class P1001BossStatus { Valid, Converted, Invalid, UnsupportedDirection, CapacityExceeded };
inline constexpr std::size_t kBossFrameBudget = 1024U * 1024U;

namespace boss_detail {

struct Record {
    std::string_view header, boss, player, title, filtered, health;
    std::uint8_t type = 0, colour = 0, overlay = 0;
};

template <typename UInt> inline std::optional<std::string_view> encodedInteger(std::string_view bytes, std::size_t& offset) {
    auto start = offset;
    if (!wire::readVarUInt<UInt>(bytes, offset)) {
        return std::nullopt;
    }
    return bytes.substr(start, offset - start);
}

inline std::optional<std::string_view> encodedString(std::string_view bytes, std::size_t& offset) {
    auto start = offset;
    auto length = wire::readVarUInt<std::uint32_t>(bytes, offset);
    if (!length || *length > bytes.size() - offset) {
        return std::nullopt;
    }
    offset += *length;
    return bytes.substr(start, offset - start);
}

inline std::optional<std::string_view> finiteHealth(std::string_view bytes, std::size_t& offset) {
    if (bytes.size() - offset < 4 || (wire::little32(bytes.substr(offset, 4)) & 0x7f800000U) == 0x7f800000U) {
        return std::nullopt;
    }
    auto span = bytes.substr(offset, 4);
    offset += 4;
    return span;
}

inline std::optional<Record> completeRecord(std::string_view frame) {
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 74) {
        return std::nullopt;
    }
    Record record;
    record.header = frame.substr(0, offset);
    auto boss = encodedInteger<std::uint64_t>(frame, offset);
    auto player = encodedInteger<std::uint64_t>(frame, offset);
    if (!boss || !player || offset == frame.size()) { return std::nullopt; }
    record.boss = *boss;
    record.player = *player;
    auto type = static_cast<std::uint8_t>(frame[offset++]);
    if (type > 8) {
        return std::nullopt;
    }
    auto title = encodedString(frame, offset);
    auto filtered = encodedString(frame, offset);
    auto percent = finiteHealth(frame, offset);
    if (!title || !filtered || !percent || frame.size() - offset != 2
        || static_cast<std::uint8_t>(frame[offset]) > 7 || static_cast<std::uint8_t>(frame[offset + 1]) > 4) {
        return std::nullopt;
    }
    record.type = type;
    record.title = *title;
    record.filtered = *filtered;
    record.health = *percent;
    record.colour = static_cast<std::uint8_t>(frame[offset]);
    record.overlay = static_cast<std::uint8_t>(frame[offset + 1]);
    return record;
}

} // namespace boss_detail

[[nodiscard]] inline P1001BossStatus validateP1001BossRecord(std::string_view frame) {
    if (frame.size() > kBossFrameBudget) {
        return P1001BossStatus::CapacityExceeded;
    }
    return boss_detail::completeRecord(frame) ? P1001BossStatus::Valid : P1001BossStatus::Invalid;
}

[[nodiscard]] inline P1001BossStatus convertP975BossBodyToP1001(std::string_view body, std::string& output) {
    if (body.size() > kBossFrameBudget) { return P1001BossStatus::CapacityExceeded; }
    std::size_t offset = 0;
    auto boss = boss_detail::encodedInteger<std::uint64_t>(body, offset);
    auto type = wire::readVarUInt<std::uint32_t>(body, offset);
    if (!boss || !type || *type > 8) { return P1001BossStatus::Invalid; }
    boss_detail::Record record;
    record.boss = *boss;
    record.type = static_cast<std::uint8_t>(*type);
    record.player = std::string_view("\0", 1);
    record.title = record.filtered = std::string_view("\0", 1);
    record.health = std::string_view("\0\0\0\0", 4);
    if (*type == 0 || *type == 5) {
        auto title = boss_detail::encodedString(body, offset);
        auto filtered = boss_detail::encodedString(body, offset);
        if (!title || !filtered) { return P1001BossStatus::Invalid; }
        record.title = *title;
        record.filtered = *filtered;
    }
    if (*type == 0 || *type == 4) {
        auto percent = boss_detail::finiteHealth(body, offset);
        if (!percent) { return P1001BossStatus::Invalid; }
        record.health = *percent;
    }
    if (*type == 1 || *type == 3 || *type == 8) {
        auto player = boss_detail::encodedInteger<std::uint64_t>(body, offset);
        if (!player) { return P1001BossStatus::Invalid; }
        record.player = *player;
    }
    if (*type == 0 || *type == 6) {
        if (body.size() - offset < 2) { return P1001BossStatus::Invalid; }
        offset += 2; // Removed sky/fog bits have no field in the p1001 record.
    }
    if (*type == 0 || *type == 6 || *type == 7) {
        auto colour = wire::readVarUInt<std::uint32_t>(body, offset);
        auto overlay = wire::readVarUInt<std::uint32_t>(body, offset);
        if (!colour || !overlay || *colour > 7 || *overlay > 4) { return P1001BossStatus::Invalid; }
        record.colour = static_cast<std::uint8_t>(*colour);
        record.overlay = static_cast<std::uint8_t>(*overlay);
    }
    if (offset != body.size()) { return P1001BossStatus::Invalid; }
    std::string converted;
    converted.append(record.boss);
    converted.append(record.player);
    converted.push_back(static_cast<char>(record.type));
    converted.append(record.title);
    converted.append(record.filtered);
    converted.append(record.health);
    converted.push_back(static_cast<char>(record.colour));
    converted.push_back(static_cast<char>(record.overlay));
    if (converted.size() > kBossFrameBudget) { return P1001BossStatus::CapacityExceeded; }
    output.swap(converted);
    return P1001BossStatus::Converted;
}

[[nodiscard]] inline P1001BossStatus convertP1001BossAcknowledgementToP975(std::string_view frame, std::string& output) {
    if (frame.size() > kBossFrameBudget) { return P1001BossStatus::CapacityExceeded; }
    auto record = boss_detail::completeRecord(frame);
    if (!record) { return P1001BossStatus::Invalid; }
    if (record->type != 1 && record->type != 3 && record->type != 8) { return P1001BossStatus::UnsupportedDirection; }
    std::string converted(record->header);
    converted.append(record->boss);
    wire::appendVarUInt32(converted, record->type);
    converted.append(record->player);
    output.swap(converted);
    return P1001BossStatus::Converted;
}

} // namespace magicstar::packet_adapters
