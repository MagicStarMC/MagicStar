#pragma once

#include "MagicStar/PacketAdapters/P121/P121Protocol.h"
#include "MagicStar/Runtime/P120Protocol.h"
#include "MagicStar/Runtime/SessionIdentity.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>

namespace magicstar {

enum class LatestLoginState { None, AwaitingLogin, Prepared, Forwarded, Closing };

[[nodiscard]] constexpr bool UsesP944ItemBinding(int protocol) {
    return protocol == 924 || protocol == 944 || packet_adapters::P121ReadinessBit(protocol) != 0;
}

[[nodiscard]] constexpr bool UsesP618Bootstrap(int protocol) noexcept { return protocol == 618; }
[[nodiscard]] constexpr bool UsesP622Bootstrap(int protocol) noexcept { return protocol == 622; }
[[nodiscard]] constexpr bool UsesP618Or622Bootstrap(int protocol) noexcept {
    return UsesP618Bootstrap(protocol) || UsesP622Bootstrap(protocol);
}
[[nodiscard]] constexpr bool UsesP630Bootstrap(int protocol) noexcept { return protocol == 630; }
[[nodiscard]] constexpr bool UsesP649Bootstrap(int protocol) noexcept { return protocol == 649; }
[[nodiscard]] constexpr bool UsesP662Bootstrap(int protocol) noexcept { return protocol == 662; }

[[nodiscard]] constexpr bool UsesLegacyWorldIdentity(int protocol) {
    return P120ReadinessBit(protocol) || protocol == 2168 || protocol == 975 || protocol == 2259 || UsesP944ItemBinding(protocol);
}

// StartGame and PlayerConnect can publish in either order. Spawn by itself
// does not establish that the primary player owns the announced actor.
[[nodiscard]] bool HasMatchingSpawnedPlayer(const auto& record) {
    return record.spawnForwarded && record.startGameForwarded && record.startGameRuntimeId != 0 &&
           record.authenticated_player && record.authenticated_player->runtime_id == record.startGameRuntimeId;
}

[[nodiscard]] inline bool OwnsLatestIngress(int protocol, LatestLoginState state) {
    return protocol == 2168 ||
           ((UsesLegacyWorldIdentity(protocol) || protocol == 1001 || protocol == 2193) &&
            state != LatestLoginState::None);
}

template<class Peer>
struct IngressSelection {
    int protocol = 0;
    std::uint64_t sequence = 0;
    std::shared_ptr<Peer> peer;
    SessionIdentity connection_identity;
};

template<class Peer>
[[nodiscard]] bool SameIngressPeer(const std::shared_ptr<Peer>& first,
                                   const std::shared_ptr<Peer>& second) {
    return first.get() == second.get() && !first.owner_before(second) && !second.owner_before(first);
}

enum class IngressIdentityStatus { Missing, Unique, Collision };
enum class IngressGenerationRemoval { Unmatched, IdentityRetained, LastIdentityBinding };

template<class Peer>
struct NativeBroadcastPeer {
    std::shared_ptr<Peer> peer;
    std::uint64_t sequence = 0;

    [[nodiscard]] bool matches(const NativeBroadcastPeer& captured) const {
        return peer && sequence == captured.sequence && SameIngressPeer(peer, captured.peer);
    }
};

// The caller serializes operations with its phase transitions. Record identity
// and sequence are fixed after bind. The weak peer lets native teardown win.
template<class Peer, class Record>
class IngressConnections {
public:
    static constexpr std::size_t Capacity = 128;
    using Selection = IngressSelection<Peer>;

    struct IdentityLookup {
        IngressIdentityStatus status = IngressIdentityStatus::Missing;
        const Peer* address = nullptr;
        Record* record = nullptr;
    };
    struct RemovedSequences {
        std::array<std::uint64_t, Capacity> values{};
        std::size_t count = 0;
    };

    [[nodiscard]] std::optional<std::uint64_t> bind(const std::shared_ptr<Peer>& peer, Record record) {
        if (!peer) return std::nullopt;
        if (mByPeer.size() >= Capacity || mByPeer.contains(peer.get())) return std::nullopt;
        record.peer = peer;
        record.sequence = ++mLastSequence;
        const auto bound = mByPeer.emplace(peer.get(), std::move(record)).first;
        try {
            mByIdentity.emplace(bound->second.identity, peer.get());
        } catch (...) {
            mByPeer.erase(bound);
            throw;
        }
        return mLastSequence;
    }

    [[nodiscard]] Record* findPeer(const Peer* address) {
        const auto it = mByPeer.find(address);
        return it == mByPeer.end() ? nullptr : &it->second;
    }

    [[nodiscard]] IdentityLookup findIdentity(const SessionIdentity& identity) {
        if (mByPeer.size() == 1) {
            auto& [address, record] = *mByPeer.begin();
            if (record.identity == identity) return {IngressIdentityStatus::Unique, address, &record};
            return {};
        }
        // For a pair, checking both records costs less than hashing both strings
        // and looking up the peer again. Expired peers still witness collisions.
        if (mByPeer.size() == 2) {
            IdentityLookup found;
            for (auto& [address, record] : mByPeer) {
                if (record.identity != identity) continue;
                if (found.record) return {IngressIdentityStatus::Collision};
                found = {IngressIdentityStatus::Unique, address, &record};
            }
            return found;
        }
        const auto [first, last] = mByIdentity.equal_range(identity);
        if (first == last) return {};
        auto next = first;
        if (++next != last) return {IngressIdentityStatus::Collision};
        return {IngressIdentityStatus::Unique, first->second, findPeer(first->second)};
    }

    [[nodiscard]] static std::shared_ptr<Peer> retain(const Peer* address, const Record& record) {
        auto peer = record.peer.lock();
        return peer && peer.get() == address ? std::move(peer) : nullptr;
    }

    [[nodiscard]] static bool matches(const Peer* address, const Record& record,
                                      const Selection& expected) {
        return record.identity == expected.connection_identity && matchesGeneration(address, record, expected);
    }

    [[nodiscard]] Record* findExact(const Selection& expected) {
        auto* record = findPeer(expected.peer.get());
        return record && matches(expected.peer.get(), *record, expected) ? record : nullptr;
    }

    [[nodiscard]] Record* findUnique(const Selection& expected) {
        const auto match = findIdentity(expected.connection_identity);
        return match.record && matchesGeneration(match.address, *match.record, expected) ? match.record : nullptr;
    }

    // A pass-through route may have no ingress token match. A native peer is
    // evidence for this broadcast only, never a replacement login identity.
    [[nodiscard]] NativeBroadcastPeer<Peer> captureNativeBroadcast(
        const Selection& route, const std::shared_ptr<Peer>& peer, int nativeProtocol
    ) {
        if (!peer) return {};
        const auto* record = findPeer(peer.get());
        if (!record) {
            if (route.sequence || findIdentity(route.connection_identity).status != IngressIdentityStatus::Missing)
                return {};
            return {peer, 0};
        }
        if (!SameIngressPeer(retain(peer.get(), *record), peer) ||
            findIdentity(record->identity).record != record) return {};
        if (route.sequence) {
            if (record->sequence != route.sequence || record->protocol != route.protocol ||
                record->identity != route.connection_identity) return {};
        } else {
            // Only the canonical NetherNet endpoint can change its ICE token.
            const auto& owner = route.connection_identity.ownerKey;
            if (record->protocol != nativeProtocol || !owner.starts_with("nethernet:") ||
                owner != record->identity.ownerKey ||
                findIdentity(route.connection_identity).status != IngressIdentityStatus::Missing) return {};
        }
        return {peer, record->sequence};
    }

    static void rejectLogin(Record& record, auto& sessions) {
        // An exact peer can be rejected before admission because its identity
        // still belongs to another generation. Only begin() grants ownership.
        const auto previous = std::exchange(record.loginState, LatestLoginState::Closing);
        if (previous == LatestLoginState::None || previous == LatestLoginState::Closing) return;
        (void)sessions.markClosing(record.identity.ownerKey, record.identity.connectionToken);
    }

    // Identity visitors may inspect or update the record without changing its
    // membership. The visitor can stop at the first decisive match.
    template<class Visitor>
    bool visitIdentity(const SessionIdentity& identity, Visitor&& visit) {
        const auto [first, last] = mByIdentity.equal_range(identity);
        for (auto index = first; index != last; ++index) {
            if (!visit(index->second, *findPeer(index->second))) return false;
        }
        return true;
    }

    // A session can expire during any lookup, while the native peer still owns
    // a slot. Queue only that generation for close. The visitor cannot erase it.
    template<class Sessions, class Visitor>
    void visitExpiredP120Logins(Sessions& sessions, typename Sessions::TimePoint now, Visitor&& close) {
        for (auto& [address, record] : mByPeer) {
            if (!P120ReadinessBit(record.protocol) || record.authenticated_player ||
                (record.loginState != LatestLoginState::AwaitingLogin &&
                 record.loginState != LatestLoginState::Prepared &&
                 record.loginState != LatestLoginState::Forwarded)) continue;
            const auto& identity = record.identity;
            const auto session = sessions.lookup(identity.ownerKey, now);
            if (session && session->connectionToken == identity.connectionToken) continue;
            if (findIdentity(identity).record != &record) continue;
            if (auto peer = retain(address, record))
                close(record, Selection{record.protocol, record.sequence, std::move(peer), identity});
        }
    }

    // Retire external metadata under the same lock before the final binding
    // disappears. A surviving binding still witnesses this identity.
    template<class RetireIdentity>
    void purgeExpired(RetireIdentity&& retireIdentity) {
        for (auto it = mByPeer.begin(); it != mByPeer.end();) {
            if (retain(it->first, it->second)) {
                ++it;
                continue;
            }
            auto const& identity = it->second.identity;
            if (mByIdentity.count(identity) == 1) retireIdentity(identity);
            it = remove(it);
        }
    }

    [[nodiscard]] RemovedSequences eraseIdentity(const SessionIdentity& identity) {
        RemovedSequences removed;
        const auto [first, last] = mByIdentity.equal_range(identity);
        for (auto index = first; index != last;) {
            const auto record = mByPeer.find(index->second);
            removed.values[removed.count++] = record->second.sequence;
            index = mByIdentity.erase(index);
            mByPeer.erase(record);
        }
        return removed;
    }

    [[nodiscard]] IngressGenerationRemoval eraseExact(const Selection& expected) {
        const auto it = mByPeer.find(expected.peer.get());
        if (it == mByPeer.end() || !matches(it->first, it->second, expected))
            return IngressGenerationRemoval::Unmatched;
        remove(it);
        return mByIdentity.contains(expected.connection_identity) ? IngressGenerationRemoval::IdentityRetained
                                                                  : IngressGenerationRemoval::LastIdentityBinding;
    }

    [[nodiscard]] std::size_t clear() {
        const auto count = mByPeer.size();
        mByIdentity.clear();
        mByPeer.clear();
        return count;
    }

    [[nodiscard]] bool empty() const noexcept { return mByPeer.empty(); }

    [[nodiscard]] bool hasLoginOwners() const {
        for (auto const& [peer, record] : mByPeer) {
            if (record.loginState != LatestLoginState::None) return true;
        }
        return false;
    }

    [[nodiscard]] std::size_t closeForShutdown() {
        // Native and passive bindings also witness ambiguous identities.
        // Keep them until the host closes their connections.
        for (auto& [peer, record] : mByPeer) {
            if (record.loginState != LatestLoginState::None) record.loginState = LatestLoginState::Closing;
        }
        return mByPeer.size();
    }

private:
    [[nodiscard]] static bool matchesGeneration(const Peer* address, const Record& record,
                                                const Selection& expected) {
        if (record.sequence != expected.sequence || record.protocol != expected.protocol) return false;
        const auto peer = retain(address, record);
        return peer && SameIngressPeer(peer, expected.peer);
    }

    struct IdentityHash {
        std::size_t operator()(const SessionIdentity& identity) const noexcept {
            const auto owner = std::hash<std::string>{}(identity.ownerKey);
            const auto token = std::hash<std::string>{}(identity.connectionToken);
            return owner ^ (token + 0x9e3779b9U + (owner << 6U) + (owner >> 2U));
        }
    };
    using PeerIndex = std::unordered_map<const Peer*, Record>;

    typename PeerIndex::iterator remove(typename PeerIndex::iterator it) {
        const auto [first, last] = mByIdentity.equal_range(it->second.identity);
        for (auto index = first; index != last; ++index) {
            if (index->second == it->first) {
                mByIdentity.erase(index);
                break;
            }
        }
        return mByPeer.erase(it);
    }

    PeerIndex mByPeer;
    std::unordered_multimap<SessionIdentity, const Peer*, IdentityHash> mByIdentity;
    std::uint64_t mLastSequence = 0;
};

} // namespace magicstar
