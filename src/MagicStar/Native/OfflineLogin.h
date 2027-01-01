#pragma once

#include "MagicStar/Native/LegacyLogin.h"
#include "MagicStar/Native/OfflineId.h"
#include "MagicStar/Native/P1219xLoginShape.h"
#include "MagicStar/Runtime/CompatibilityPolicy.h"
#include "MagicStar/Native/P2259OnlineLogin.h"
#include "MagicStar/PacketAdapters/Common/LoginFrame.h"
#include "MagicStar/Runtime/IngressConnections.h"

#include <cstddef>
#include <cstring>
#include <string>
#include <string_view>

namespace magicstar::native {

struct OfficialProfile;

// ABI shared with LegacyLogin.dll. Every field is NUL-terminated.
struct OfflineIdentityWire {
    char xuid[32];
    char name[64];
    char key[256];
    char uuid[37];
    char selfSignedId[37];
};
static_assert(sizeof(OfflineIdentityWire) == 426);
static_assert(offsetof(OfflineIdentityWire, xuid) == 0 && offsetof(OfflineIdentityWire, name) == 32 &&
              offsetof(OfflineIdentityWire, key) == 96 && offsetof(OfflineIdentityWire, uuid) == 352 &&
              offsetof(OfflineIdentityWire, selfSignedId) == 389);
using VerifyOfflineLogin = int (*)(const char*, std::uint32_t, OfflineIdentityWire*);
inline VerifyOfflineLogin verifyOfflineLogin = nullptr;
inline VerifyOfflineLogin verifyLegacySelfSigned = nullptr;

constexpr int kOfflineLoginVerified = 4;

struct OfflineLogin {
    LegacyIdentity identity{};
    std::string selfSignedId;
};

// Caller holds the ingress lock. A retained proof cannot outlive its
// generation, or be consumed again even by the same decoded LoginPacket.
template<class Peer, class Record>
[[nodiscard]] std::shared_ptr<OfflineLogin> consumeOfflineProof(
    IngressConnections<Peer, Record>& connections, IngressSelection<Peer> const& captured,
    std::shared_ptr<OfflineLogin> const& proof, Packet const* decoded) {
    auto* current = connections.findUnique(captured);
    if (!current || !CompatibilityPolicy::supports(current->protocol) || current->loginState != LatestLoginState::Forwarded ||
        !decoded || current->decodedLogin != decoded || !proof || current->offlineLogin != proof) return {};
    return std::move(current->offlineLogin);
}

// Only a verifier result with a complete, canonical local identity can cross the DLL boundary.
inline int prepareOfflineLogin(std::string_view frame, packet_adapters::LoginPrefix prefix,
                               VerifyOfflineLogin verify, OfflineLogin& out) {
    out = {};
    if (!verify || prefix.status != packet_adapters::LoginFrameStatus::Ready ||
        prefix.protocol_offset > frame.size() || frame.size() - prefix.protocol_offset < 4) return 0;
    auto offset = prefix.protocol_offset + 4;
    const auto size = packet_adapters::wire::readVarUInt<std::uint32_t>(frame, offset);
    if (!size || *size != frame.size() - offset) return 0;
    OfflineIdentityWire wire{};
    const auto status = verify(frame.data() + offset, *size, &wire);
    if (status != kOfflineLoginVerified) return status > 0 ? -1 : status;
    if (wire.xuid[31] || wire.name[63] || wire.key[255] || wire.uuid[36] || wire.selfSignedId[36]) return -1;
    if (!canonicalXuid(wire.xuid) || !wire.name[0] || !wire.key[0] ||
        std::strlen(wire.uuid) != 36 || canonicalOfflineId(wire.uuid) != wire.uuid ||
        std::strlen(wire.selfSignedId) != 36 || canonicalOfflineId(wire.selfSignedId) != wire.selfSignedId) return -1;
    std::memcpy(out.identity.xuid, wire.xuid, sizeof(out.identity.xuid));
    std::memcpy(out.identity.name, wire.name, sizeof(out.identity.name));
    std::memcpy(out.identity.key, wire.key, sizeof(out.identity.key));
    std::memcpy(out.identity.uuid, wire.uuid, sizeof(out.identity.uuid));
    out.selfSignedId = wire.selfSignedId;
    return kOfflineLoginVerified;
}

struct LoginChecks {
    int online = 0;
    int offline = 0;
    OfflineLogin proof{};
};

inline LoginChecks checkLogin(int protocol, std::string& frame, packet_adapters::LoginPrefix prefix,
                               VerifyOnlineLogin online, VerifyOfflineLogin offline) {
    LoginChecks checks;
    if (!CompatibilityPolicy::supports(protocol)) return checks;
    const auto envelope = LegacyChainEnvelope(protocol);
    if (envelope != ChainEnvelope::Native) {
        const auto shape = login_shape::observe(frame, prefix);
        if (envelope == ChainEnvelope::Direct) {
            if (shape.shape != "chain_only") return checks;
        } else if (shape.layout != "self_signed" ||
                   (shape.shape != "certificate_empty_token" && shape.shape != "certificate_no_token_field")) {
            return checks;
        }
        checks.offline = prepareOfflineLogin(frame, prefix, offline, checks.proof);
        if (checks.offline == kOfflineLoginVerified && envelope == ChainEnvelope::Direct &&
            !login_shape::wrapLegacyChain(frame, prefix, login_shape::ChainAuthentication::SelfSigned)) {
            checks.proof = {};
            checks.offline = -1;
        }
        return checks;
    }
    if (protocol != 2259) {
        const auto shape = login_shape::observe(frame, prefix);
        if (shape.layout != "self_signed" ||
            (shape.shape != "token_only" && shape.shape != "certificate_with_token")) return checks;
    }
    checks.online = prepareOnlineLogin(frame, prefix, online);
    if (checks.online != 1)
        checks.offline = prepareOfflineLogin(frame, prefix, offline, checks.proof);
    return checks;
}

} // namespace magicstar::native
