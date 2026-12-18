#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <optional>
#include <utility>
#include <variant>

namespace magicstar {

enum class RecipeTraffic { Directory, Unlocks };
enum class RecipeRoute { Ready, Deferred, Rejected };

// Used under the owning connection's ingress lock. The designated sender
// converts and sends one packet at a time without holding that lock.
template <typename Packet, typename RecipeCatalog>
class RecipeDelivery {
public:
    using Catalog = std::shared_ptr<const RecipeCatalog>;
    using PendingPacket = std::unique_ptr<Packet>;
    using OwnedPacket = std::shared_ptr<const Packet>;

    struct RecipeSendTicket {
        std::uint64_t generation;
        std::uint64_t number;
        friend constexpr bool operator==(RecipeSendTicket, RecipeSendTicket) = default;
    };

    struct OwnedRecipeSend {
        RecipeSendTicket ticket;
        RecipeTraffic traffic;
        OwnedPacket packet;
        Catalog catalog;
    };

    [[nodiscard]] RecipeRoute route(RecipeTraffic traffic, PendingPacket& packet, Catalog& catalog) {
        if (mOwnedGeneration || !packet) return RecipeRoute::Rejected;
        mUsedLegacy = true;
        const auto bytes = packet->body().size();
        if (bytes > packet_adapters::kP2225InventoryBodyBudget) return RecipeRoute::Rejected;
        if (!mSending && (mCatalog || traffic == RecipeTraffic::Directory)) {
            // Only the first directory can overtake early unlocks: they need
            // its set of names before they can be translated.
            mSending = true;
            catalog = mCatalog;
            return RecipeRoute::Ready;
        }
        // Count packets already taken by the sender so reentry cannot make
        // this drain keep running indefinitely.
        if (mDeferredCount >= kDeferredPacketLimit ||
            bytes > packet_adapters::kP2225InventoryBodyBudget - mDeferredBytes) {
            return RecipeRoute::Rejected;
        }
        mDeferred.push_back({traffic, std::move(packet)});
        ++mDeferredCount;
        mDeferredBytes += bytes;
        return RecipeRoute::Deferred;
    }

    void advance(Catalog published, PendingPacket& next, Catalog& catalog) {
        if (mOwnedGeneration) return;
        mUsedLegacy = true;
        if (published) mCatalog = std::move(published);
        const auto ready = firstReady();
        if (ready != mDeferred.end()) {
            catalog = mCatalog;
            next = std::move(std::get<PendingPacket>(ready->packet));
            mDeferred.erase(ready);
            return;
        }
        mSending = false;
        resetDeferredCredits();
    }

    // Only the opt-in recipe lane uses this route. The record's exact native
    // peer, generation and item binding are witnessed by the caller, outside
    // this queue's methods. Active escrow survives a known no-call yield.
    [[nodiscard]] RecipeRoute routeOwned(std::uint64_t generation, RecipeTraffic traffic,
                                         OwnedPacket packet, std::optional<OwnedRecipeSend>& ready) {
        ready.reset();
        if (!generation || mUsedLegacy || (mOwnedGeneration && mOwnedGeneration != generation) ||
            mOwnedPhase == OwnedPhase::Abandoned || mOwnedPhase == OwnedPhase::Closed)
            return RecipeRoute::Rejected;
        mOwnedGeneration = generation;
        const auto bytes = packet ? packet->body().size() : 0;
        if (!packet || bytes > packet_adapters::kP2225InventoryBodyBudget) {
            abandonOwnedLane();
            return RecipeRoute::Rejected;
        }
        // The first directory can be admitted independently of the bounded
        // earlier unlocks. A paused escrow always keeps precedence.
        if (!mOwnedActive && ((mDeferred.empty() && mCatalog) ||
             (!mCatalog && traffic == RecipeTraffic::Directory && firstReady() == mDeferred.end()))) {
            mOwnedActive = OwnedActive{traffic, std::move(packet)};
        } else {
            if (mDeferredCount >= kDeferredPacketLimit ||
                bytes > packet_adapters::kP2225InventoryBodyBudget - mDeferredBytes) {
                // Skipping a directory because the queue overflowed would
                // leave future unlocks dependent on a different catalog.
                abandonOwnedLane();
                return RecipeRoute::Rejected;
            }
            try {
                mDeferred.push_back({traffic, std::move(packet)});
            } catch (...) {
                abandonOwnedLane();
                return RecipeRoute::Rejected;
            }
            ++mDeferredCount;
            mDeferredBytes += bytes;
            // Before the first catalog, a directory either becomes escrow or
            // queues behind escrow. With neither, only unlocks can be queued;
            // this new unlock cannot start a send or release charged credits.
            if (traffic == RecipeTraffic::Unlocks && !mCatalog && !mOwnedActive)
                return RecipeRoute::Deferred;
        }
        ready = reserveOwnedNext();
        if (mOwnedPhase == OwnedPhase::Abandoned) return RecipeRoute::Rejected;
        return ready ? RecipeRoute::Ready : RecipeRoute::Deferred;
    }

    [[nodiscard]] bool cancelOwnedBeforeCall(RecipeSendTicket ticket) noexcept {
        if (!holdsOwned(ticket, OwnedPhase::Reserved)) return false;
        mOwnedTicket.reset();
        mOwnedPhase = OwnedPhase::Idle;
        // Leave the active frame in escrow; it, not any newcomer, is next.
        return true;
    }

    [[nodiscard]] bool markOwnedCallStarted(RecipeSendTicket ticket) noexcept {
        if (!holdsOwned(ticket, OwnedPhase::Reserved)) return false;
        mOwnedPhase = OwnedPhase::Started;
        return true;
    }

    [[nodiscard]] bool isOwnedCallStarted(RecipeSendTicket ticket) const noexcept {
        return holdsOwned(ticket, OwnedPhase::Started);
    }

    [[nodiscard]] bool markOwnedCallReturned(RecipeSendTicket ticket) noexcept {
        if (!holdsOwned(ticket, OwnedPhase::Started)) return false;
        mOwnedPhase = OwnedPhase::Returned;
        return true;
    }

    [[nodiscard]] bool commitOwned(RecipeSendTicket ticket, Catalog published,
                                   std::optional<OwnedRecipeSend>& next) noexcept {
        next.reset();
        if (!holdsOwned(ticket, OwnedPhase::Returned)) return false;
        if ((mOwnedActive->traffic == RecipeTraffic::Directory) != bool(published)) {
            abandonOwnedLane();
            return false;
        }
        if (published) mCatalog = std::move(published);
        advanceOwnedHead(next);
        return true;
    }

    // An invalid unsent unlock has no dependents, unlike a directory. Only
    // skip that precise head; a failed directory ends this generation's lane.
    [[nodiscard]] bool skipOwnedUnlockBeforeCall(RecipeSendTicket ticket,
                                                  std::optional<OwnedRecipeSend>& next) noexcept {
        next.reset();
        if (!holdsOwned(ticket, OwnedPhase::Reserved) || mOwnedActive->traffic != RecipeTraffic::Unlocks)
            return false;
        advanceOwnedHead(next);
        return true;
    }

    [[nodiscard]] bool abandonOwned(RecipeSendTicket ticket) noexcept {
        if (!mOwnedTicket || *mOwnedTicket != ticket) return false;
        abandonOwnedLane();
        return true;
    }

    [[nodiscard]] Catalog const& ownedLastCommittedCatalog() const noexcept { return mCatalog; }

    void close() noexcept {
        mCatalog.reset();
        mDeferred.clear();
        mDeferredCount = 0;
        mDeferredBytes = 0;
        mSending = false;
        if (mOwnedGeneration) {
            mOwnedActive.reset();
            mOwnedTicket.reset();
            mOwnedPhase = OwnedPhase::Closed;
        }
    }

private:
    struct Deferred {
        RecipeTraffic traffic;
        std::variant<PendingPacket, OwnedPacket> packet;
    };

    enum class OwnedPhase { Idle, Reserved, Started, Returned, Abandoned, Closed };
    struct OwnedActive {
        RecipeTraffic traffic;
        OwnedPacket packet;
    };

    [[nodiscard]] typename std::deque<Deferred>::iterator firstReady() noexcept {
        if (mCatalog) return mDeferred.begin();
        // An early unlock needs the names from the first usable directory.
        return std::find_if(mDeferred.begin(), mDeferred.end(), [](const Deferred& entry) {
            return entry.traffic == RecipeTraffic::Directory;
        });
    }

    void resetDeferredCredits() noexcept {
        mDeferredCount = mDeferred.size();
        mDeferredBytes = 0;
        for (const auto& entry : mDeferred) {
            mDeferredBytes += std::visit([](const auto& packet) { return packet->body().size(); }, entry.packet);
        }
    }

    [[nodiscard]] bool holdsOwned(RecipeSendTicket ticket, OwnedPhase phase) const noexcept {
        return mOwnedActive && mOwnedTicket && *mOwnedTicket == ticket && mOwnedPhase == phase;
    }

    [[nodiscard]] std::optional<OwnedRecipeSend> reserveOwnedNext() noexcept {
        if (mOwnedPhase != OwnedPhase::Idle) return {};
        if (!mOwnedActive) {
            const auto ready = firstReady();
            if (ready != mDeferred.end()) {
                mOwnedActive = OwnedActive{ready->traffic, std::move(std::get<OwnedPacket>(ready->packet))};
                mDeferred.erase(ready);
            }
        }
        if (!mOwnedActive) {
            // Escrowed and already delivered deferred packets counted until
            // this drain stopped, even though they are no longer in the FIFO.
            resetDeferredCredits();
            return {};
        }
        if (mLastOwnedTicket == std::numeric_limits<std::uint64_t>::max()) {
            abandonOwnedLane();
            return {};
        }
        mOwnedTicket = RecipeSendTicket{mOwnedGeneration, ++mLastOwnedTicket};
        mOwnedPhase = OwnedPhase::Reserved;
        return OwnedRecipeSend{*mOwnedTicket, mOwnedActive->traffic, mOwnedActive->packet, mCatalog};
    }

    void advanceOwnedHead(std::optional<OwnedRecipeSend>& next) noexcept {
        mOwnedActive.reset();
        mOwnedTicket.reset();
        mOwnedPhase = OwnedPhase::Idle;
        next = reserveOwnedNext();
    }

    // This is an exact old-lane fault, not a connection close or a rollback
    // of possibly sent effects. Preserve the last legitimately committed catalog.
    void abandonOwnedLane() noexcept {
        mDeferred.clear();
        mDeferredCount = mDeferredBytes = 0;
        mOwnedActive.reset();
        mOwnedTicket.reset();
        mOwnedPhase = OwnedPhase::Abandoned;
    }

    static constexpr std::size_t kDeferredPacketLimit = 512;
    Catalog mCatalog;
    std::deque<Deferred> mDeferred;
    std::size_t mDeferredCount = 0;
    std::size_t mDeferredBytes = 0;
    bool mSending = false;
    bool mUsedLegacy = false;
    std::uint64_t mOwnedGeneration = 0;
    std::uint64_t mLastOwnedTicket = 0;
    OwnedPhase mOwnedPhase = OwnedPhase::Idle;
    std::optional<OwnedActive> mOwnedActive;
    std::optional<RecipeSendTicket> mOwnedTicket;
};

} // namespace magicstar
