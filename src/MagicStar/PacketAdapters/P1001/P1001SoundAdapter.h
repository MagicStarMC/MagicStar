#pragma once

#include "MagicStar/PacketAdapters/Common/PacketWire.h"

namespace magicstar::packet_adapters {

struct SoundEventIdentity {
    std::uint32_t canonicalId;
    std::string_view name;
};

enum class P1001SoundStatus { Converted, Invalid, Unmapped, CapacityExceeded };

// Local resource policies, independent of the protocol's string encoding limit.
inline constexpr std::size_t kSoundFrameBudget = 1024U * 1024U;
inline constexpr std::size_t kSoundNameBudget = 1024;

namespace sound_detail {

inline std::optional<std::string_view> readName(std::string_view bytes, std::size_t& offset) {
    auto length = wire::readVarUInt<std::uint32_t>(bytes, offset);
    if (!length || *length == 0 || *length > kSoundNameBudget || *length > bytes.size() - offset) {
        return std::nullopt;
    }
    auto name = bytes.substr(offset, *length);
    offset += *length;
    return name;
}

inline bool readPosition(std::string_view bytes, std::size_t& offset) {
    if (bytes.size() - offset < 12) {
        return false;
    }
    for (unsigned index = 0; index < 3; ++index) {
        if ((wire::little32(bytes.substr(offset + index * 4, 4)) & 0x7f800000U) == 0x7f800000U) {
            return false;
        }
    }
    offset += 12;
    return true;
}

inline bool validTail(std::string_view bytes, std::size_t offset) {
    if (!readPosition(bytes, offset) || !wire::readVarUInt<std::uint32_t>(bytes, offset)) {
        return false;
    }
    auto entityLength = wire::readVarUInt<std::uint32_t>(bytes, offset);
    if (!entityLength || *entityLength > bytes.size() - offset) {
        return false;
    }
    offset += *entityLength;
    if (bytes.size() - offset < 11 || static_cast<std::uint8_t>(bytes[offset]) > 1
        || static_cast<std::uint8_t>(bytes[offset + 1]) > 1) {
        return false;
    }
    offset += 10; // Two bools and the unchanged fixed-width entity unique ID.
    auto hasFirePosition = static_cast<std::uint8_t>(bytes[offset++]);
    if (hasFirePosition > 1 || (hasFirePosition == 1 && !readPosition(bytes, offset))) {
        return false;
    }
    return offset == bytes.size();
}

inline bool validIdentity(SoundEventIdentity identity) {
    return !identity.name.empty() && identity.name.size() <= kSoundNameBudget;
}

} // namespace sound_detail

// Borrow only protocol metadata for exact native map lookup; full tail validation follows conversion.
[[nodiscard]] inline std::optional<std::string_view> inspectP1001SoundName(std::string_view frame) {
    if (frame.size() > kSoundFrameBudget) {
        return std::nullopt;
    }
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 123) {
        return std::nullopt;
    }
    return sound_detail::readName(frame, offset);
}

[[nodiscard]] inline P1001SoundStatus convertP975SoundBodyToP1001(
    std::string_view body, SoundEventIdentity identity, std::string& convertedBody
) {
    if (body.size() > kSoundFrameBudget) {
        return P1001SoundStatus::CapacityExceeded;
    }
    std::size_t offset = 0;
    auto id = wire::readVarUInt<std::uint32_t>(body, offset);
    if (!id || !sound_detail::validTail(body, offset)) {
        return P1001SoundStatus::Invalid;
    }
    if (!sound_detail::validIdentity(identity) || *id != identity.canonicalId) {
        return P1001SoundStatus::Unmapped;
    }
    std::string converted;
    wire::appendVarUInt32(converted, static_cast<std::uint32_t>(identity.name.size()));
    converted.append(identity.name);
    if (body.size() - offset > kSoundFrameBudget - converted.size()) {
        return P1001SoundStatus::CapacityExceeded;
    }
    converted.append(body.substr(offset));
    convertedBody.swap(converted);
    return P1001SoundStatus::Converted;
}

[[nodiscard]] inline P1001SoundStatus convertP1001SoundFrameToP975(
    std::string_view frame, SoundEventIdentity identity, std::string& convertedFrame
) {
    if (frame.size() > kSoundFrameBudget) {
        return P1001SoundStatus::CapacityExceeded;
    }
    std::size_t offset = 0;
    auto header = wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!header || *header > 0x3fffU || (*header & 0x3ffU) != 123) {
        return P1001SoundStatus::Invalid;
    }
    auto headerEnd = offset;
    auto name = sound_detail::readName(frame, offset);
    if (!name || !sound_detail::validTail(frame, offset)) {
        return P1001SoundStatus::Invalid;
    }
    if (!sound_detail::validIdentity(identity) || *name != identity.name) {
        return P1001SoundStatus::Unmapped;
    }
    std::string converted(frame.substr(0, headerEnd));
    wire::appendVarUInt32(converted, identity.canonicalId);
    if (frame.size() - offset > kSoundFrameBudget - converted.size()) {
        return P1001SoundStatus::CapacityExceeded;
    }
    converted.append(frame.substr(offset));
    convertedFrame.swap(converted);
    return P1001SoundStatus::Converted;
}

} // namespace magicstar::packet_adapters
