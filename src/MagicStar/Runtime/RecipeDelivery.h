#pragma once

#include "MagicStar/PacketAdapters/P2225/P2225Inventory.h"

#include <algorithm>
#include <cstddef>
#include <deque>
#include <memory>
#include <utility>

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

    [[nodiscard]] RecipeRoute route(RecipeTraffic traffic, PendingPacket& packet, Catalog& catalog) {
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
        if (published) mCatalog = std::move(published);
        auto ready = mDeferred.begin();
        if (!mCatalog) {
            // A skipped first directory leaves earlier unlocks dependent on
            // the next usable directory, even if it arrived reentrantly.
            ready = std::find_if(ready, mDeferred.end(), [](const Deferred& entry) {
                return entry.traffic == RecipeTraffic::Directory;
            });
        }
        if (ready != mDeferred.end()) {
            catalog = mCatalog;
            next = std::move(ready->packet);
            mDeferred.erase(ready);
            return;
        }
        mSending = false;
        mDeferredCount = mDeferred.size();
        mDeferredBytes = 0;
        for (const auto& entry : mDeferred) mDeferredBytes += entry.packet->body().size();
    }

    void close() noexcept {
        mCatalog.reset();
        mDeferred.clear();
        mDeferredCount = 0;
        mDeferredBytes = 0;
        mSending = false;
    }

private:
    struct Deferred {
        RecipeTraffic traffic;
        PendingPacket packet;
    };

    static constexpr std::size_t kDeferredPacketLimit = 512;
    Catalog mCatalog;
    std::deque<Deferred> mDeferred;
    std::size_t mDeferredCount = 0;
    std::size_t mDeferredBytes = 0;
    bool mSending = false;
};

} // namespace magicstar
