#pragma once

#    define MAGICSTAR_P1001_LOGIN_CANARY_BUILD 0

#    define MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD 0

#include "MagicStar/Native/HookManager.h"
#include "MagicStar/ProtocolRegistry.h"
#include "MagicStar/Runtime/CallbackGate.h"
#include "MagicStar/Runtime/IngressConnections.h"
#include "mc/common/SubClientId.h"
#include "mc/network/NetworkIdentifier.h"

#include <atomic>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#    include <thread>

class BatchedNetworkPeer;
class Level;
class LoginPacket;
class NetworkSystem;
class Packet;
class StartGamePacket;
enum class MinecraftPacketIds : int;

namespace ll::event {
class ListenerBase;
}
namespace ll::event::inline player {
class PlayerAttackEvent;
class PlayerConnectEvent;
}
namespace ll::event::inline world {
class ServerLevelTickEvent;
}
namespace ll::mod {
class NativeMod;
}

namespace magicstar {

namespace native {
struct BroadcastTerrainReuse;
struct PacketSend;
struct P1001BackendSelection;
struct P1001OwnedBackend;
struct P1001BackendWorldAssets;
}

namespace packet_adapters {
struct InventoryRequestObservation;
struct InventoryResponseObservation;
struct InventoryUpdateObservation;
enum class P1001BackendDispatchStatus;
}

class P1001BackendDeliveryToken;

struct NativeBootstrapHeader {
    int clientNetworkVersion;
    SubClientId senderSubId;
};

enum class RequestDisposition {
    PassOriginal,
    NativeVersionReject,
    ForwardP1001Settings,
    Drop,
};

enum class NativeHookLifecycle {
    Inactive,
    Active,
    RemovalPending,
    Stopping,
};

class MagicStar {
public:
    using SessionKey = std::string;

    static MagicStar& getInstance();

    MagicStar();

    [[nodiscard]] ll::mod::NativeMod& getSelf() const { return mSelf; }

    bool load();
    bool enable();
    bool disable();
    bool unload();

    [[nodiscard]] auto enterNativeCallback() noexcept { return mCallbacks.tryEnter(); }
    [[nodiscard]] bool isStopping() const noexcept {
        return mHookLifecycle.load(std::memory_order_acquire) == NativeHookLifecycle::Stopping;
    }

    // Called by the RequestNetworkSettings hook. Rejection is delegated to the
    // native version-mismatch path because disconnectClient is unsafe this early.
    RequestDisposition processRequest(NetworkIdentifier const& source,
                                      NativeBootstrapHeader header, std::shared_ptr<BatchedNetworkPeer>& admittedPeer
    );

    void bindIngress(NetworkIdentifier const& source, std::shared_ptr<BatchedNetworkPeer> const& peer,
                     int protocol, std::uint64_t admission) noexcept;
    void observeIngress(BatchedNetworkPeer const* peer, std::string_view frame
    ) noexcept;

    [[nodiscard]] native::P1001BackendSelection captureP1001Ingress(const BatchedNetworkPeer*) noexcept;
    [[nodiscard]] native::P1001BackendSelection selectP1001Recipient(NetworkSystem&, const NetworkIdentifier&) noexcept;
    [[nodiscard]] std::unique_lock<std::mutex> lockP1001BackendOwner(const native::P1001BackendSelection&);
    [[nodiscard]] std::unique_lock<std::mutex> lockCurrentP1001Backend(
        const native::P1001BackendSelection&);
    [[nodiscard]] packet_adapters::P1001BackendDispatchStatus forwardP1001NativeBootstrap(
        const native::P1001BackendSelection&, std::uint32_t packet_id, std::string& frame);
    [[nodiscard]] bool confirmP1001NativeControl(
        const native::P1001BackendSelection&, const P1001BackendDeliveryToken&);
    [[nodiscard]] IngressSelection<BatchedNetworkPeer> BeginNativeClose(
        NetworkSystem&, NetworkIdentifier const&, CallbackGate::Lease const&) noexcept;
    void FinishNativeClose(IngressSelection<BatchedNetworkPeer> const&) noexcept;
    void onServerTick(ll::event::ServerLevelTickEvent& event);

private:
    void onPlayerConnect(ll::event::PlayerConnectEvent& event);
    bool installHooks();
    bool removeRuntimeListeners();
    void stopRuntimeAdmission(CallbackGate::Generation) noexcept;
    void revokeAdmissionsLocked() noexcept;
    void clearRuntimeState();
    // The caller holds mIngressMutex when committing a request admission.
    [[nodiscard]] bool IsRequestAdmissionCurrentLocked(std::uint64_t admission) const;
    [[nodiscard]] std::optional<SessionInsertResult> BeginRequestSession(
        const SessionIdentity& identity, int protocol, std::uint64_t admission);
    void PurgeExpiredIngressLocked();
    void RetireIngressIdentityLocked(SessionIdentity const& identity);

    ll::mod::NativeMod&                                  mSelf;
    ProtocolRegistry                                     mRegistry;
    SessionMap<SessionKey>                               mSessions;
    std::atomic_flag                                     mHookControlBusy{};
    CallbackGate                                        mCallbacks;
    std::vector<std::shared_ptr<ll::event::ListenerBase>> mListeners;
    std::atomic<NativeHookLifecycle>                     mHookLifecycle{NativeHookLifecycle::Inactive};
    native::HookManager                                 mNativeHooks;
    struct IngressRecord {
        std::weak_ptr<BatchedNetworkPeer> peer;
        SessionIdentity identity;
        std::uint64_t sequence;
        NetworkIdentifier::Type transport;
        int protocol;
        bool firstFrameObserved = false;
        std::shared_ptr<native::P1001OwnedBackend> p1001_backend;
    };
    using IngressLedger = IngressConnections<BatchedNetworkPeer, IngressRecord>;
    std::mutex mIngressMutex;
    IngressLedger mIngressConnections;
    std::uint64_t mRequestAdmissionEpoch = 0; // Protected by mIngressMutex.
    [[nodiscard]] bool hasP1001OwnersLocked();
    [[nodiscard]] std::size_t retireP1001OwnersLocked();
    std::thread::id mP1001LevelThread;
    std::shared_ptr<const native::P1001BackendWorldAssets> mP1001World;
};

} // namespace magicstar
