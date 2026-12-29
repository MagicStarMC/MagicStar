#pragma once

#include "MagicStar/Native/LegacyLogin.h"
#include "MagicStar/Native/P1219xLoginShape.h"
#include "mc/certificates/identity/GameServerToken.h"
#include "mc/certificates/identity/PlayerAuthenticationInfo.h"

#include <memory>
#include <type_traits>

namespace magicstar::native {

// A missing proof means that the original BDS authentication path owns the
// request. An invalid signed chain must never be retried as another login type.
enum class ProofStatus { Native, Verified, Invalid };

struct LoginProof {
    ProofStatus status;
    std::shared_ptr<VerifiedLogin> verified{};
};

inline LoginProof verifyLoginEnvelope(int protocol, std::string& frame, packet_adapters::LoginPrefix prefix) {
    const auto envelope = LegacyChainEnvelope(protocol);
    if (envelope == ChainEnvelope::Native || !verifyLegacyLogin) return {ProofStatus::Native};
    std::string certificate;
    std::string_view request;
    if (envelope == ChainEnvelope::Certificate) {
        certificate = login_shape::certificateRequest(frame, prefix);
        request = certificate;
    } else if (login_shape::observe(frame, prefix).shape == "chain_only") {
        auto offset = prefix.protocol_offset + 4;
        const auto length = packet_adapters::wire::readVarUInt<std::uint32_t>(frame, offset);
        if (!length || *length != frame.size() - offset) return {ProofStatus::Invalid};
        request = std::string_view(frame).substr(offset, *length);
    }
    if (request.empty()) return {ProofStatus::Native};
    auto proof = std::make_shared<VerifiedLogin>();
    const auto status = verifyLegacyLogin(request.data(), static_cast<std::uint32_t>(request.size()), &proof->identity);
    if (status != 4 || (envelope == ChainEnvelope::Direct && !login_shape::wrapLegacyChain(frame, prefix)))
        return {ProofStatus::Invalid};
    return {ProofStatus::Verified, std::move(proof)};
}

// The 26.32 SDK exposes an aggregate containing a typed WebToken. Its
// value initializer constructs the token and clears the three local flags.
template<class Token = GameServerToken>
PlayerAuthenticationInfo emptyAccount() {
    if constexpr (std::is_aggregate_v<Token>) return Token{}.getTrustedInfo();
    else return Token(std::string{}).getTrustedInfo();
}

// 26.20 predates BestDisplayName and IsLocal. Fill only fields present on
// this server. No name, platform identity or permission comes from ClientData.
template<class Info = PlayerAuthenticationInfo>
Info legacyAccount(const LegacyIdentity& identity) {
    Info info = emptyAccount();
    info.Xuid.get() = identity.xuid;
    info.XboxLiveName.get() = identity.name;
    if constexpr (requires { info.BestDisplayName; }) info.BestDisplayName.get() = identity.name;
    info.PublicKey.get() = identity.key;
    info.AuthenticatedUuid = mce::UUID::fromString(identity.uuid);
    if constexpr (requires { info.IsHost; }) info.IsHost = false;
    if constexpr (requires { info.IsLocal; }) info.IsLocal = false;
    return info;
}

} // namespace magicstar::native
