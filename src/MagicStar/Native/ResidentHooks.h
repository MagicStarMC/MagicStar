#pragma once

#include <array>
#include <cstddef>
#include <utility>

namespace magicstar::native {

enum class NetworkHook {
    RequestSettings,
    ConnectionClose,
    IngressReceive,
    LegacyLogin,
    SingleSend,
    Broadcast,
    LoginReadFailure,
    LoginReadLocation,
    LoginPacketRead,
    LoginDevicePlatform,
    LegacyOnlineValidation,
    PlayerListEntry,
    AddPlayerPayload,
    Count
};

// The control thread owns the ledger. Once a patch is published, its detour
// and trampoline belong to the process lifetime on the pinned loader.
class ResidentHooks {
public:
    [[nodiscard]] bool installed(NetworkHook hook) const noexcept {
        return mInstalled[static_cast<std::size_t>(hook)];
    }

    template <class Install>
    int ensure(NetworkHook hook, Install&& install) {
        auto& installed = mInstalled[static_cast<std::size_t>(hook)];
        if (installed) return 0;
        mPatchAttempted = true;
        const int status = std::forward<Install>(install)();
        installed = status == 0;
        return status;
    }

    [[nodiscard]] bool mayHavePublished() const noexcept { return mPatchAttempted; }

private:
    std::array<bool, static_cast<std::size_t>(NetworkHook::Count)> mInstalled{};
    bool mPatchAttempted = false;
};

} // namespace magicstar::native
