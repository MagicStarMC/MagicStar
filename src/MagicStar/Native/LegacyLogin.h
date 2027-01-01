#pragma once

#include "MagicStar/Runtime/P120Protocol.h"

#include <cstdint>

class Packet;

namespace magicstar::native {

enum class ChainEnvelope { Native, Direct, Certificate };

[[nodiscard]] constexpr ChainEnvelope LegacyChainEnvelope(int protocol) noexcept {
    if (P120ReadinessBit(protocol)) return ChainEnvelope::Direct;
    switch (protocol) {
    case 685: case 686: case 712: case 729: case 748: case 766:
    case 776: case 786: case 800: return ChainEnvelope::Direct;
    case 818: case 819: case 827: case 844: case 859: case 860:
        return ChainEnvelope::Certificate;
    default: return ChainEnvelope::Native;
    }
}

struct LegacyIdentity {
    char xuid[32], name[64], key[256], uuid[37];
};
static_assert(sizeof(LegacyIdentity) == 389);
using VerifyLegacyLogin = int (*)(const char*, std::uint32_t, LegacyIdentity*);
inline VerifyLegacyLogin verifyLegacyLogin = nullptr;

struct VerifiedLogin {
    LegacyIdentity identity;
    Packet const* decoded = nullptr;
};

} // namespace magicstar::native
