#pragma once

#include "MagicStar/Common/PacketCursor.h"
#include "MagicStar/PacketAdapters/Common/NetworkSubChunkView.h"

#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace magicstar::packet_adapters {

// One cache per connection generation. BDS continues to emit uncached sections.
// Only the projected 685 storage prefix is content addressed, never block entities.
class P685BlobCache {
    static constexpr std::size_t maxBytes = 8 * 1024 * 1024;
    static constexpr std::size_t maxEntries = 4095;
    std::mutex mutex;
    std::unordered_map<std::uint64_t, std::string> pending;
    std::size_t bytes = 0;

    static void appendHash(std::string& out, std::uint64_t hash) {
        for (unsigned shift = 0; shift < 64; shift += 8) out.push_back(static_cast<char>(hash >> shift));
    }

public:
    template<typename Hash>
    bool advertise(std::string_view body, Hash hash, std::string& output) {
        if (body.size() > maxBytes) return false;
        detail::PacketCursor c(body);
        if (c.boolean()) return false;
        c.vars(4);
        const auto count = c.count(c.little32(), 6);
        if (!count || count > maxEntries) return false;
        std::string target(body.substr(0, c.offset()));
        target[0] = '\1';
        std::unordered_map<std::uint64_t, std::string_view> staged;
        for (std::uint32_t i = 0; i < count; ++i) {
            target.append(c.readBytes(3));
            const auto result = c.byte();
            const auto payload = c.readString();
            target.push_back(static_cast<char>(result));
            std::uint64_t key = 0;
            if (result == 1) {
                const auto view = NetworkSubChunkView::readPrefix(payload);
                if (!view) return false;
                const auto storage = payload.substr(0, view->consumedBytes());
                key = hash(storage);
                if (!key || key == UINT64_MAX) return false;
                const auto [entry, inserted] = staged.emplace(key, storage);
                if (!inserted && entry->second != storage) return false;
                const auto tail = payload.substr(storage.size());
                wire::appendVarUInt32(target, static_cast<std::uint32_t>(tail.size()));
                target.append(tail);
            } else if (result != 6 || !payload.empty()) return false;
            const auto map = c.byte();
            if (map > 3) return false;
            target.push_back(static_cast<char>(map));
            if (map == 1) target.append(c.readBytes(256));
            appendHash(target, key);
            if (!c.valid() || target.size() > maxBytes) return false;
        }
        if (!c.finished() || staged.empty() || target.size() >= body.size()) return false;
        std::scoped_lock lock(mutex);
        std::size_t added = 0, fresh = 0;
        for (const auto& [key, storage] : staged) {
            const auto found = pending.find(key);
            if (found != pending.end()) {
                if (found->second != storage) return false;
            } else {
                added += storage.size();
                ++fresh;
            }
        }
        // Never evict an outstanding promise. Fall back to the original inline packet.
        if (bytes + added > maxBytes || pending.size() + fresh > maxEntries) return false;
        for (const auto& [key, storage] : staged)
            if (pending.try_emplace(key, storage).second) bytes += storage.size();
        output.swap(target);
        return true;
    }

    // Retain recently served blobs for repeated advertisements and delayed misses.
    // Once a hash is acknowledged, later advertisements can reinsert it.
    bool respond(std::string_view body, std::vector<std::string>& frames) {
        detail::PacketCursor c(body);
        const auto misses = c.var32(), hits = c.var32();
        if (!c.valid() || misses > maxEntries || hits > maxEntries - misses ||
            body.size() - c.offset() != 8ULL * (misses + hits)) return false;
        std::unordered_set<std::uint64_t> seen;
        std::vector<std::string> replies;
        std::scoped_lock lock(mutex);
        for (std::uint32_t i = 0; i < misses + hits; ++i) {
            const auto key = c.little64();
            if (!seen.insert(key).second) return false;
            const auto found = pending.find(key);
            if (found == pending.end()) {
                if (i < misses) return false;
                continue;
            }
            if (i >= misses) continue;
            auto& frame = replies.emplace_back();
            wire::appendVarUInt32(frame, 136);
            frame.push_back('\1');
            appendHash(frame, key);
            wire::appendVarUInt32(frame, static_cast<std::uint32_t>(found->second.size()));
            frame.append(found->second);
        }
        for (const auto key : seen) {
            if (auto node = pending.extract(key)) bytes -= node.mapped().size();
        }
        frames.swap(replies);
        return true;
    }
};

} // namespace magicstar::packet_adapters
