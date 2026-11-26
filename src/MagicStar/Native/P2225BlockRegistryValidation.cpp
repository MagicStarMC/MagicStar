#include "MagicStar/MagicStar.h"

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "MagicStar/Native/BlockRegistrySnapshot.h"
#include "MagicStar/PacketAdapters/P2225BlockProjection.h"

#include "ll/api/mod/NativeMod.h"
#include "ll/api/service/Bedrock.h"

#include <cstddef>
#include <cstdint>

namespace magicstar {

namespace {
[[nodiscard]] bool verifyP2225BlockRegistryProjection(
    native::NativeBlockRegistrySnapshot const& snapshot, native::NativeBlockRegistryFailure& failure
) {
    if (snapshot.blockTypes != 1480) {
        failure.phase = "projection_type_count";
        return false;
    }
    if (snapshot.states.size() != packet_adapters::detail::kP2225BlockProjectionRows.size()) {
        failure.phase = "projection_state_count";
        return false;
    }
    for (std::size_t index = 0; index < snapshot.states.size(); ++index) {
        const auto& state = snapshot.states[index];
        if (packet_adapters::matchesP2225BlockProjectionSource(state.networkId, state.rawHash)) continue;
        failure.phase = "projection_source";
        failure.states = static_cast<std::uint32_t>(index);
        failure.blockType.clear();
        failure.networkId = state.networkId;
        failure.canonicalHash = failure.computedHash = failure.cachedHash = state.rawHash;
        return false;
    }
    return true;
}
} // namespace

bool MagicStar::validateP2225BlockRegistryAbi() {
    native::NativeBlockRegistryFailure failure;
    try {
        auto level = ll::service::getLevel();
        if (level) {
            auto snapshot = native::collectNativeBlockRegistry(*level, failure);
            if (snapshot && verifyP2225BlockRegistryProjection(*snapshot, failure)
                && native::publishNativeBlockRegistry(*snapshot, getSelf().getDataDir() / "latest-block-registry.bin", failure)) {
                getSelf().getLogger().info(
                    "MagicStar latest_block_registry stage=native_registry_verified types={} states={} palette={} bytes={}",
                    snapshot->blockTypes, snapshot->states.size(), snapshot->paletteType, snapshot->bytes.size());
                getSelf().getLogger().info(
                    "MagicStar latest_block_projection stage=native_source_verified states={}", snapshot->states.size());
                return true;
            }
        }
    } catch (...) {}
    getSelf().getLogger().warn(
        "MagicStar latest_block_registry stage=native_registry_rejected phase={} states={} block_type={} network_id={} canonical_hash={} computed_hash={} cached_hash={}",
        failure.phase, failure.states, failure.blockType, failure.networkId,
        failure.canonicalHash, failure.computedHash, failure.cachedHash);
    return false;
}

} // namespace magicstar
#endif
