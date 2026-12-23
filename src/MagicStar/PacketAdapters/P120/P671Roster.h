#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225Roster.h"

namespace magicstar::packet_adapters {

inline constexpr std::uint32_t kP671PlayerListPacketId = 63;

namespace detail {

class P671ClassicRosterSkin final : public P1001SkinWriter {
public:
    P671ClassicRosterSkin(P2225RosterWriter& body, bool& trusted, bool& unsupported)
        : P1001SkinWriter(body, trusted, unsupported), unsupported_(unsupported) {}

    void Count(std::uint32_t count) {
        if (count != 0) unsupported_ = true; // No animated or persona data in this profile.
        P1001SkinWriter::Count(count);
    }

    void Flag(bool value) {
        if (flagsSeen_++ < 3 && value) unsupported_ = true; // Premium, persona and persona cape.
        P1001SkinWriter::Flag(value);
    }

private:
    bool& unsupported_;
    unsigned flagsSeen_ = 0;
};

} // namespace detail

// 671 has a packet-level action; the 2225 entry-level variant and roster
// colour do not exist there. Only project the already authenticated
// recipient's own record, never another player's identity or guessed skin.
[[nodiscard]] inline PlayerListConversionStatus ProjectP2225SelfRosterToP671(
    std::string_view body, std::string_view ownUuid, std::int64_t ownUniqueId, std::string& target) {
    using Status = PlayerListConversionStatus;
    if (body.size() > 512 * 1024) return Status::TooLarge;
    if (ownUuid.size() != 36 || !ownUniqueId) return Status::Unsupported;
    detail::P2225RosterCursor cursor(body);
    const auto count = cursor.var32();
    if (!cursor.valid()) return Status::Malformed;
    if (count > 1) return Status::Unsupported;
    detail::P2225RosterBudget budget{body.size()};
    detail::P2225RosterWriter projected(budget);
    if (count == 0) {
        if (!cursor.finished()) return Status::Malformed;
        projected.byte(0);
        projected.var32(0);
    } else {
        auto prefix = cursor;
        const auto variant = prefix.var32();
        const auto action = prefix.byte();
        const auto uuid = prefix.take(16);
        if (!prefix.valid() || variant > 1 || action > 1 || variant == action) return Status::Malformed;
        if (detail::p2225RosterPackUuid(uuid) != ownUuid) return Status::Unsupported;
        if (action == 0) {
            const auto id = prefix.var<std::uint64_t>();
            if (!prefix.valid()) return Status::Malformed;
            if (std::bit_cast<std::int64_t>((id >> 1) ^ (std::uint64_t{0} - (id & 1U))) != ownUniqueId)
                return Status::Unsupported;
        }

        detail::P2225RosterWriter entry(budget);
        std::uint8_t checkedAction = 0;
        bool trusted = false;
        bool unsupported = false;
        if (!detail::ReadRosterEntry<detail::P671ClassicRosterSkin>(
                cursor, entry, checkedAction, trusted, unsupported) || !cursor.finished())
            return Status::Malformed;
        if (budget.exceeded) return Status::TooLarge;
        if (unsupported) return Status::Unsupported;
        auto bytes = entry.release();
        if (action == 0) {
            if (bytes.size() < 7 || bytes[bytes.size() - 5] != 0) return Status::Unsupported;
            bytes.resize(bytes.size() - 4); // Only modern roster colour is unrepresentable.
        }
        projected.byte(action);
        projected.var32(1);
        // The entry was already charged on write; charge only the prefix and
        // trailing trust byte against that same native+legacy size budget.
        auto result = projected.release();
        result.append(bytes);
        if (action == 0 && budget.charge(1)) result.push_back(static_cast<char>(trusted));
        if (budget.exceeded) return Status::TooLarge;
        target.swap(result);
        return Status::Converted;
    }
    if (budget.exceeded) return Status::TooLarge;
    target = projected.release();
    return Status::Converted;
}

} // namespace magicstar::packet_adapters
