#pragma once

#include <cstdint>
#include <optional>

namespace magicstar {

// Serialize only the observational main snapshot/delta marks for this
// generation. Conflicting or omitted updates invalidate the baseline;
// nothing here can admit a client request or synthesize an inventory.
class P120MainInventoryDisplayState {
public:
    [[nodiscard]] std::optional<std::uint64_t> reserve(bool fullSnapshot) noexcept {
        if (mInFlight) {
            ++mRevision;
            mPublished = false;
            return std::nullopt;
        }
        if (!fullSnapshot && !mPublished) return std::nullopt;
        if (fullSnapshot) mPublished = false;
        mInFlight = true;
        return ++mRevision;
    }

    [[nodiscard]] bool canSubmit(std::uint64_t ticket) const noexcept {
        return mInFlight && mRevision == ticket;
    }

    void finish(std::uint64_t ticket, bool fullSnapshot, bool submitted) noexcept {
        const bool current = canSubmit(ticket);
        mInFlight = false;
        if (!current || !submitted) mPublished = false;
        else if (fullSnapshot) mPublished = true;
    }

private:
    std::uint64_t mRevision = 0;
    bool mPublished = false;
    bool mInFlight = false;
};

} // namespace magicstar
