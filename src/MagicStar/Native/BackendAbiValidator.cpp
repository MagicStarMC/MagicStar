#include "MagicStar/Native/BackendAbiValidator.h"

#include "MagicStar/BackendProfile.h"
#include "MagicStar/Native/BdsImageVerifier.h"

#include "ll/api/Versions.h"
#include "ll/api/io/Logger.h"

#include "mc/network/IPacketHandlerDispatcher.h"
#include "mc/network/MinecraftPackets.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/packet/RequestNetworkSettingsPacketPayload.h"

#include <cstddef>

namespace magicstar::native {
namespace {

static_assert(sizeof(RequestNetworkSettingsPacketPayload) == 4,
              "MagicStar requires the native RequestNetworkSettings payload layout");
static_assert(offsetof(RequestNetworkSettingsPacketPayload, mClientNetworkVersion) == 0,
              "MagicStar requires the protocol field at payload offset zero");
static_assert(sizeof(NetworkIdentifier) == 176,
              "MagicStar requires the native NetworkIdentifier layout");
static_assert(sizeof(IPacketHandlerDispatcher) == sizeof(void*),
              "MagicStar requires the Windows x64 dispatcher interface layout");

// The virtual destructor precedes handle. The pinned Windows x64 SDK emits
// vcall{8} here, which the LL slot resolver does not recognize.
constexpr std::size_t kRequestSettingsHandleSlot = 1;

} // namespace

bool validateBackendAbi(ll::io::Logger& logger) {
    const auto llProtocol = ll::getNetworkProtocolVersion();
    const auto loaderVersion = ll::getLoaderVersion().to_string();

    logger.info(
        "MagicStar ABI target: canonical_protocol={}, ll_reported_protocol={}, bds_sha256={}, "
        "bds_version={}, ll_version={}, ll_reported_version={}",
        backend::kProtocol,
        llProtocol,
        backend::kBdsImageSha256,
        backend::kBdsImageVersion,
        backend::kLeviLaminaVersion,
        loaderVersion
    );

    if (loaderVersion != backend::kLeviLaminaVersion) {
        logger.error("MagicStar disabled: LeviLamina version {} does not match pinned version {}",
                     loaderVersion, backend::kLeviLaminaVersion);
        return false;
    }

    if (llProtocol != backend::kProtocol) {
        logger.error(
            "MagicStar disabled: LeviLamina target protocol {} does not match canonical protocol {}",
            llProtocol,
            backend::kProtocol
        );
        return false;
    }

    return verifyBdsImage(logger);
}

std::uintptr_t resolveRequestSettingsDispatcher(ll::io::Logger& logger) {
    // The packet's named dispatcher specialization is absent in the SDK.
    auto request = MinecraftPackets::createPacket(MinecraftPacketIds::RequestNetworkSettings);
    if (!request || request->getId() != MinecraftPacketIds::RequestNetworkSettings || !request->mHandler) {
        logger.error("MagicStar disabled: native request dispatcher unavailable packet={} handler={}",
                     static_cast<bool>(request), request && request->mHandler);
        return 0;
    }
    auto table = *reinterpret_cast<void* const* const*>(request->mHandler);
    const auto target = reinterpret_cast<std::uintptr_t>(table[kRequestSettingsHandleSlot]);
    if (!target) logger.error("MagicStar disabled: native request dispatcher target missing");
    return target;
}

} // namespace magicstar::native
