#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace magicstar {

// Received-input metadata only. Native positions are read afresh by the level
// callback; no actor pointer, account identity or coordinate is retained here.
class MovementPositionProbe {
public:
    struct Pending {
        std::string ownerKey;
        std::string connectionToken;
        std::uint64_t sequence;
        std::uint64_t inputs;
    };

    explicit MovementPositionProbe(std::size_t capacity = 128) : mCapacity(capacity) {}

    [[nodiscard]] bool noteInput(std::string const& owner, std::string const& token, std::uint64_t tick) {
        std::scoped_lock lock(mMutex);
        auto entry = mRecords.find(owner);
        if (entry == mRecords.end()) {
            if (mRecords.size() >= mCapacity) { return false; }
            entry = mRecords.emplace(owner, Record{token, ++mSequence, 0, 0, tick}).first;
        } else if (entry->second.token != token) { return false; }
        auto& record = entry->second;
        if (record.inputs == record.reported && quiet(record, tick)) {
            record.inputs = 0;
            record.reported = 0;
        }
        ++record.inputs;
        record.lastInputTick = tick;
        return true;
    }

    [[nodiscard]] std::vector<Pending> pending(std::uint64_t tick) const {
        std::scoped_lock lock(mMutex);
        std::vector<Pending> result;
        for (auto const& [owner, record] : mRecords) {
            if (record.inputs != record.reported && quiet(record, tick)) {
                result.push_back({owner, record.token, record.sequence, record.inputs});
            }
        }
        return result;
    }

    [[nodiscard]] bool commit(Pending const& sample, std::uint64_t tick) {
        std::scoped_lock lock(mMutex);
        auto entry = mRecords.find(sample.ownerKey);
        if (entry == mRecords.end() || entry->second.token != sample.connectionToken
            || entry->second.sequence != sample.sequence || entry->second.inputs != sample.inputs
            || entry->second.reported == sample.inputs || !quiet(entry->second, tick)) { return false; }
        entry->second.reported = sample.inputs;
        return true;
    }

    void erase(std::string const& owner, std::string const& token) {
        std::scoped_lock lock(mMutex);
        auto entry = mRecords.find(owner);
        if (entry != mRecords.end() && entry->second.token == token) { mRecords.erase(entry); }
    }

    void clear() {
        std::scoped_lock lock(mMutex);
        mRecords.clear();
    }

private:
    struct Record {
        std::string token;
        std::uint64_t sequence;
        std::uint64_t inputs;
        std::uint64_t reported;
        std::uint64_t lastInputTick;
    };
    [[nodiscard]] static bool quiet(Record const& record, std::uint64_t tick) {
        return tick >= record.lastInputTick && tick - record.lastInputTick >= 2;
    }

    std::size_t const mCapacity;
    mutable std::mutex mMutex;
    std::unordered_map<std::string, Record> mRecords;
    std::uint64_t mSequence = 0;
};

} // namespace magicstar
