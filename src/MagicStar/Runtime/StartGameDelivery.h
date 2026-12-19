#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <utility>

namespace magicstar {

struct P2168StartGameIdentity {
    std::uint64_t runtime_id;
    std::int64_t unique_id;
    bool operator==(P2168StartGameIdentity const&) const = default;
};

struct P2168StartGameReservation {
    P2168StartGameIdentity player;
    std::uint64_t ticket = 0;
    bool cancelled = false;
};

enum class P2168StartGameSend { Reserved, Coalesced, Rejected };
enum class StartGameDelivery { NotInvoked, Confirmed, Failed };

// Reserve and settle under the ingress lock. A ticket distinguishes retries
// for the same player and generation after a skipped native call.
[[nodiscard]] P2168StartGameSend ReserveStartGame(auto& record, P2168StartGameReservation& attempt) {
    const auto player = attempt.player;
    const auto& pending = record.pending_start_game;
    if (record.startGameFailed || !player.runtime_id ||
        (record.startGameForwarded && (record.startGameRuntimeId != player.runtime_id ||
                                       record.startGamePlayerUniqueId != player.unique_id)) ||
        (record.authenticated_player && record.authenticated_player->runtime_id != player.runtime_id) ||
        (pending && (pending->cancelled || pending->player != player))) {
        return P2168StartGameSend::Rejected;
    }
    if (pending || record.startGameForwarded) return P2168StartGameSend::Coalesced;
    if (record.startGameTicket == std::numeric_limits<std::uint64_t>::max()) return P2168StartGameSend::Rejected;
    attempt.ticket = ++record.startGameTicket;
    record.pending_start_game = attempt;
    return P2168StartGameSend::Reserved;
}

// Run unlocked. A false send result means the origin was never called.
// Once invoked, an exception or lost witness makes replay unsafe.
[[nodiscard]] StartGameDelivery InvokeStartGame(auto&& send, auto&& stillCurrent) noexcept {
    try {
        if (!send()) return StartGameDelivery::NotInvoked;
        if (stillCurrent()) return StartGameDelivery::Confirmed;
    } catch (...) {}
    return StartGameDelivery::Failed;
}

void FinishStartGame(auto& connections, const auto& route, const P2168StartGameReservation& attempt,
                     StartGameDelivery delivery, auto&& current, auto&& close) {
    auto* record = connections.findExact(route);
    if (!record || !record->pending_start_game || record->pending_start_game->ticket != attempt.ticket ||
        record->pending_start_game->player != attempt.player) return;
    const auto held = std::exchange(record->pending_start_game, std::nullopt);
    if (held->cancelled || delivery == StartGameDelivery::NotInvoked) return;

    const bool active = current() == record;
    const auto& player = held->player;
    if (delivery != StartGameDelivery::Confirmed || !active ||
        (record->authenticated_player && record->authenticated_player->runtime_id != player.runtime_id)) {
        // A replacement or ambiguous identity must never receive the old close.
        // Latch failure before allocating any disconnect request.
        record->startGameFailed = true;
        if (active) close(*record);
        return;
    }
    record->startGameForwarded = true;
    record->startGameRuntimeId = player.runtime_id;
    record->startGamePlayerUniqueId = player.unique_id;
}

} // namespace magicstar
