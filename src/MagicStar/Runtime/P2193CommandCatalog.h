#pragma once

#include <memory>
#include <thread>

namespace magicstar {

// All access is serialized by the connection ledger. Only the native writer
// owns an unpublished revision, so skipped and throwing sends expire naturally.
class P2193CommandCatalog {
    struct Revision {
        std::thread::id writer = std::this_thread::get_id();
    };

public:
    using Ticket = std::shared_ptr<const Revision>;
    using Selection = std::weak_ptr<const Revision>;

    [[nodiscard]] Ticket replace() {
        auto next = std::make_shared<Revision>();
        mPublished.reset();
        mSending = false;
        mCurrent = next;
        return next;
    }

    [[nodiscard]] bool beginSend(const Ticket& ticket) {
        if (!ticket || ticket != mCurrent.lock() || ticket->writer != std::this_thread::get_id() ||
            mSending || mPublished) return false;
        mSending = true;
        return true;
    }

    bool publish(const Ticket& ticket) {
        if (!ticket || !mSending || ticket != mCurrent.lock() ||
            ticket->writer != std::this_thread::get_id()) return false;
        mPublished = ticket;
        mSending = false;
        return true;
    }

    [[nodiscard]] Selection select() const {
        if (mPublished) return mPublished;
        const auto current = mCurrent.lock();
        if (mSending && current && current->writer == std::this_thread::get_id()) return current;
        return {};
    }

    [[nodiscard]] bool matches(const Selection& expected) const {
        const auto current = select().lock();
        return current && current == expected.lock();
    }

private:
    Selection mCurrent;
    Ticket mPublished;
    bool mSending = false;
};

} // namespace magicstar
