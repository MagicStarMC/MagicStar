#pragma once

#include "MagicStar/PacketAdapters/PacketWire.h"

#include <array>
#include <bit>
#include <cmath>
#include <utility>
#include <vector>

namespace magicstar::packet_adapters {

enum class PlayerListConversionStatus { Converted, Malformed, Unsupported, TooLarge };
inline constexpr std::size_t kP2225PlayerListBudget = 8U * 1024U * 1024U;

namespace detail {
class P2225RosterCursor {
public:
    explicit P2225RosterCursor(std::string_view bytes) : mBytes(bytes) {}
    std::string_view take(std::size_t count) {
        if (!mValid || count > remaining()) { mValid = false; return {}; }
        auto bytes = mBytes.substr(mOffset, count);
        mOffset += count;
        return bytes;
    }
    template <typename UInt> UInt var() {
        if (!mValid) { return 0; }
        auto value = wire::readVarUInt<UInt>(mBytes, mOffset);
        if (!value) { mValid = false; return 0; }
        return *value;
    }
    std::uint32_t var32() { return var<std::uint32_t>(); }
    std::uint8_t byte() { auto bytes = take(1); return bytes.empty() ? 0 : static_cast<std::uint8_t>(bytes[0]); }
    bool boolean() { auto value = byte(); if (value > 1) { mValid = false; } return value != 0; }
    std::uint32_t fixed32() { auto bytes = take(4); return valid() ? wire::little32(bytes) : 0; }
    std::string_view slice() { auto count = var32(); return take(count); }
    bool countFits(std::uint32_t count, std::size_t minimum) const { return valid() && count <= remaining() / minimum; }
    std::size_t offset() const { return mOffset; }
    std::size_t remaining() const { return mBytes.size() - mOffset; }
    std::string_view since(std::size_t start) const { return mBytes.substr(start, mOffset - start); }
    bool valid() const { return mValid; }
    bool finished() const { return valid() && remaining() == 0; }
private:
    std::string_view mBytes;
    std::size_t mOffset = 0;
    bool mValid = true;
};

// The input and every emitted body share one allocation/expansion allowance.
struct P2225RosterBudget {
    std::size_t used;
    bool exceeded = false;
    bool charge(std::size_t size) {
        if (exceeded || size > kP2225PlayerListBudget - used) { exceeded = true; return false; }
        used += size;
        return true;
    }
};

class P2225RosterWriter {
public:
    explicit P2225RosterWriter(P2225RosterBudget& budget) : mBudget(budget) {}
    void append(std::string_view bytes) { if (mBudget.charge(bytes.size())) { mBytes.append(bytes); } }
    void byte(std::uint8_t value) { char encoded = static_cast<char>(value); append(std::string_view(&encoded, 1)); }
    void var32(std::uint32_t value) { std::string encoded; wire::appendVarUInt32(encoded, value); append(encoded); }
    void fixed32(std::uint32_t value) {
        std::array<char, 4> encoded{};
        for (unsigned i = 0; i < 4; ++i) { encoded[i] = static_cast<char>(value >> (i * 8)); }
        append(std::string_view(encoded.data(), encoded.size()));
    }
    void text(std::string_view value) { var32(static_cast<std::uint32_t>(value.size())); append(value); }
    std::string release() { return std::move(mBytes); }
private:
    P2225RosterBudget& mBudget;
    std::string mBytes;
};

inline constexpr std::array<std::string_view, 30> kRosterPieceNames{
    "persona_unknown", "persona_skeleton", "persona_body", "persona_skin", "persona_bottom",
    "persona_feet", "persona_dress", "persona_top", "persona_high_pants", "persona_hand",
    "persona_outerwear", "persona_facial_hair", "persona_mouth", "persona_eyes", "persona_hair",
    "persona_hood", "persona_back", "persona_face_accessory", "persona_head", "persona_legs",
    "persona_left_leg", "persona_right_leg", "persona_arms", "persona_left_arm", "persona_right_arm",
    "persona_capes", "persona_classic_skin", "persona_emote", "persona_coco", "unsupported"
};
inline constexpr std::array<std::string_view, 30> kRosterShortPieceNames{
    "unknown", "skeleton", "body", "skin", "bottom", "feet", "dress", "top", "high_pants", "hands",
    "outerwear", "facialhair", "mouth", "eyes", "hair", "hood", "back", "faceaccessory", "head", "legs",
    "leftleg", "rightleg", "arms", "leftarm", "rightarm", "capes", "classicskin", "emote", "coco", "unsupported"
};

inline bool p2225RosterTrust(std::string_view text) {
    if (text.size() != 4) { return false; }
    constexpr std::string_view expected = "true";
    for (std::size_t i = 0; i < text.size(); ++i) {
        auto ch = static_cast<unsigned char>(text[i]);
        if (ch >= 'A' && ch <= 'Z') { ch += 'a' - 'A'; }
        if (ch != static_cast<unsigned char>(expected[i])) { return false; }
    }
    return true;
}

inline std::string p2225RosterColour(std::string_view colour) {
    constexpr char hex[] = "0123456789abcdef";
    std::string text = "#";
    for (std::size_t i = colour.size(); i != 0; --i) {
        auto value = static_cast<std::uint8_t>(colour[i - 1]);
        text.push_back(hex[value >> 4]);
        text.push_back(hex[value & 15]);
    }
    return text;
}

inline std::string p2225RosterPackUuid(std::string_view bytes) {
    constexpr char hex[] = "0123456789abcdef";
    std::string text;
    text.reserve(36);
    for (std::size_t i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) { text.push_back('-'); }
        auto value = static_cast<std::uint8_t>(bytes[(i / 8) * 8 + 7 - i % 8]);
        text.push_back(hex[value >> 4]);
        text.push_back(hex[value & 15]);
    }
    return text;
}

inline bool copyP2225RosterImage(P2225RosterCursor& cursor, P2225RosterWriter& writer) {
    auto start = cursor.offset();
    auto width = cursor.fixed32();
    auto height = cursor.fixed32();
    auto pixels = cursor.slice();
    auto area = static_cast<std::uint64_t>(width) * height;
    if (!cursor.valid() || area > kP2225PlayerListBudget / 4 || area * 4 != pixels.size()) { return false; }
    writer.append(cursor.since(start));
    return true;
}

inline bool copyP2225RosterSkin(
    P2225RosterCursor& cursor, P2225RosterWriter& writer, std::string_view playFab,
    bool& trusted, bool& unsupported
) {
    writer.text(cursor.slice());
    writer.text(playFab);
    writer.text(cursor.slice());
    if (!copyP2225RosterImage(cursor, writer)) { return false; }
    auto animations = cursor.var32();
    if (!cursor.countFits(animations, 15)) { return false; }
    writer.fixed32(animations);
    for (std::uint32_t i = 0; i < animations; ++i) {
        if (!copyP2225RosterImage(cursor, writer)) { return false; }
        auto type = cursor.var32();
        auto frames = cursor.take(4);
        if (!cursor.valid() || !std::isfinite(std::bit_cast<float>(wire::little32(frames)))) { return false; }
        auto expression = cursor.var32();
        if (type < 1 || type > 3 || expression > 1) { unsupported = true; }
        writer.fixed32(type);
        writer.append(frames);
        writer.fixed32(expression);
    }
    if (!copyP2225RosterImage(cursor, writer)) { return false; }
    for (unsigned i = 0; i < 5; ++i) { writer.text(cursor.slice()); }
    auto arm = cursor.byte();
    if (arm > 1) { unsupported = true; }
    writer.text(arm == 0 ? "slim" : "wide");
    auto colour = cursor.take(4);
    if (!cursor.valid()) { return false; }
    auto alpha = static_cast<std::uint8_t>(colour[3]);
    if (alpha != 0 && alpha != 255) { unsupported = true; }
    writer.text(alpha == 0 ? "#0" : p2225RosterColour(colour.substr(0, 3)));
    auto pieces = cursor.var32();
    if (!cursor.countFits(pieces, 23)) { return false; }
    writer.fixed32(pieces);
    for (std::uint32_t i = 0; i < pieces; ++i) {
        writer.text(cursor.slice());
        auto type = cursor.fixed32();
        if (type >= kRosterPieceNames.size() || type == 28) { unsupported = true; }
        writer.text(type < kRosterPieceNames.size() ? kRosterPieceNames[type] : std::string_view{});
        auto uuid = cursor.take(16);
        if (!cursor.valid()) { return false; }
        writer.text(p2225RosterPackUuid(uuid));
        writer.byte(cursor.boolean());
        writer.text(cursor.slice());
    }
    auto tints = cursor.var32();
    if (!cursor.countFits(tints, 17)) { return false; }
    writer.fixed32(tints);
    for (std::uint32_t i = 0; i < tints; ++i) {
        auto name = cursor.slice();
        std::string_view legacy;
        for (std::size_t type = 0; type < kRosterPieceNames.size(); ++type) {
            if (name == kRosterPieceNames[type] || name == kRosterShortPieceNames[type]) {
                if (type != 28) { legacy = kRosterPieceNames[type]; }
                break;
            }
        }
        if (legacy.empty()) { unsupported = true; }
        writer.text(legacy);
        writer.fixed32(4);
        for (unsigned c = 0; c < 4; ++c) {
            auto tint = cursor.take(4);
            if (!cursor.valid()) { return false; }
            writer.text(p2225RosterColour(tint));
        }
    }
    for (unsigned i = 0; i < 5; ++i) { writer.byte(cursor.boolean()); }
    trusted = p2225RosterTrust(cursor.slice());
    (void)cursor.slice(); // ProfileHash has no legacy display field; native verification is untouched.
    return cursor.valid();
}
} // namespace detail

[[nodiscard]] inline PlayerListConversionStatus convertP2225PlayerListToP1001(
    std::string_view body, std::vector<std::string>& output
) {
    using Status = PlayerListConversionStatus;
    if (body.size() > kP2225PlayerListBudget) { return Status::TooLarge; }
    detail::P2225RosterCursor cursor(body);
    detail::P2225RosterBudget budget{body.size()};
    auto count = cursor.var32();
    if (!cursor.valid() || count > 1000 || !cursor.countFits(count, 18)) { return Status::Malformed; }
    struct Run { std::uint8_t action; std::uint32_t count = 0; std::string entries; std::string trust; };
    std::vector<Run> runs;
    bool unsupported = false;
    for (std::uint32_t i = 0; i < count; ++i) {
        auto variant = cursor.var32();
        auto action = cursor.byte();
        if (!cursor.valid() || variant > 1 || action > 1 || variant == action) { return Status::Malformed; }
        detail::P2225RosterWriter entry(budget);
        entry.append(cursor.take(16));
        bool trusted = false;
        if (action == 0) {
            auto start = cursor.offset();
            (void)cursor.var<std::uint64_t>();
            (void)cursor.slice();
            (void)cursor.slice();
            entry.append(cursor.since(start));
            auto playFab = cursor.slice();
            start = cursor.offset();
            (void)cursor.slice();
            (void)cursor.take(4);
            entry.append(cursor.since(start));
            if (!detail::copyP2225RosterSkin(cursor, entry, playFab, trusted, unsupported)) { return Status::Malformed; }
            for (unsigned b = 0; b < 3; ++b) { entry.byte(cursor.boolean()); }
            auto colour = cursor.take(4);
            if (!cursor.valid()) { return Status::Malformed; }
            // Both native and legacy rosters use little-endian 0xAARRGGBB.
            entry.append(colour);
        }
        if (!cursor.valid()) { return Status::Malformed; }
        if (runs.empty() || runs.back().action != action) { runs.push_back(Run{action}); }
        auto& run = runs.back();
        ++run.count;
        run.entries.append(entry.release());
        if (action == 0 && budget.charge(1)) { run.trust.push_back(trusted ? '\x01' : '\0'); }
    }
    if (!cursor.finished()) { return Status::Malformed; }
    if (unsupported) { return Status::Unsupported; }
    if (runs.empty()) { runs.push_back(Run{0}); }
    std::vector<std::string> converted;
    converted.reserve(runs.size());
    for (auto& run : runs) {
        detail::P2225RosterWriter prefix(budget);
        prefix.byte(run.action);
        prefix.var32(run.count);
        auto bytes = prefix.release();
        bytes.append(run.entries);
        bytes.append(run.trust);
        converted.push_back(std::move(bytes));
    }
    if (budget.exceeded) { return Status::TooLarge; }
    output.swap(converted);
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
