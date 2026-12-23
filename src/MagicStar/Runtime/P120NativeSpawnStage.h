#pragma once

#include <cstdint>

namespace magicstar {

enum class P120SpawnReservation : std::uint8_t { NoPeer, PrefixIncomplete, Duplicate, Reserved };

// Per retained peer, never per owner or global setting. The caller must
// already have authenticated with BDS, checked the submitted old world
// profile, and intercepted an actual native PlayerSpawn before reserving.
class P120NativeSpawnStage {
public:
    void publisherSubmitted() noexcept { mPublisherSubmitted = true; }

    void columnSubmitted(bool requestsSubChunks) noexcept {
        if (requestsSubChunks) mRequestColumnSubmitted = true;
        else mInlineColumnSubmitted = true;
    }

    void subChunkRequestForwarded() noexcept {
        if (mRequestColumnSubmitted) mSubChunkRequestForwarded = true;
    }

    [[nodiscard]] constexpr bool needsRequestedTerrain() const noexcept {
        return !mInlineColumnSubmitted && mRequestColumnSubmitted &&
            mSubChunkRequestForwarded && !mRequestedTerrainSubmitted;
    }

    void requestedTerrainSubmitted() noexcept {
        if (needsRequestedTerrain()) mRequestedTerrainSubmitted = true;
    }

    [[nodiscard]] constexpr bool terrainSubmitted() const noexcept {
        return mPublisherSubmitted && (mInlineColumnSubmitted || mRequestedTerrainSubmitted);
    }

    [[nodiscard]] P120SpawnReservation reserveActualSpawn(bool prefixReady) noexcept {
        if (mStage != Stage::Waiting) return P120SpawnReservation::Duplicate;
        if (!prefixReady || !terrainSubmitted()) return P120SpawnReservation::PrefixIncomplete;
        mStage = Stage::Submitting;
        return P120SpawnReservation::Reserved;
    }

    void finishActualSpawn(bool submitted) noexcept {
        if (mStage == Stage::Submitting)
            mStage = submitted ? Stage::Submitted : Stage::Waiting;
    }

    [[nodiscard]] constexpr bool spawnSubmitted() const noexcept {
        return mStage == Stage::Submitted || mStage == Stage::Acknowledged;
    }

    [[nodiscard]] constexpr bool acknowledgementForwarded() const noexcept {
        return mStage == Stage::Acknowledged;
    }

    [[nodiscard]] bool forwardClientAcknowledgement() noexcept {
        if (mStage != Stage::Submitted) return false;
        mStage = Stage::Acknowledged;
        return true;
    }

    void observeNativeInitialisation(bool actualInitialisedPlayer) noexcept {
        mNativeInitialised = acknowledgementForwarded() && actualInitialisedPlayer;
    }

    [[nodiscard]] constexpr bool nativeInitialised() const noexcept {
        return acknowledgementForwarded() && mNativeInitialised;
    }

private:
    enum class Stage : std::uint8_t { Waiting, Submitting, Submitted, Acknowledged };
    Stage mStage = Stage::Waiting;
    bool mPublisherSubmitted = false;
    bool mInlineColumnSubmitted = false;
    bool mRequestColumnSubmitted = false;
    bool mSubChunkRequestForwarded = false;
    bool mRequestedTerrainSubmitted = false;
    bool mNativeInitialised = false;
};

} // namespace magicstar
