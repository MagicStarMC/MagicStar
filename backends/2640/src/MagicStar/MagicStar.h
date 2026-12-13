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

#    include "MagicStar/Native/P2168BackendBusinessSend.h"
#    include "MagicStar/PacketAdapters/P2193ResourcePacks.h"
#    include "mc/network/NetworkPeer.h"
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
}

namespace packet_adapters {
class P2168PreparedBusinessEgress;
struct InventoryRequestObservation;
struct InventoryResponseObservation;
struct InventoryUpdateObservation;
}

struct NativeBootstrapHeader {
    int clientNetworkVersion;
    SubClientId senderSubId;
};

enum class RequestDisposition {
    PassOriginal,
    NativeVersionReject,
    Drop,
    ForwardP2168Settings,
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
                                      NativeBootstrapHeader header
                                      , IngressSelection<BatchedNetworkPeer>& captured
    );

    [[nodiscard]] bool IsP2168SettingsProbeCurrent(
        NetworkIdentifier const&, IngressSelection<BatchedNetworkPeer> const&) noexcept;
    [[nodiscard]] IngressSelection<BatchedNetworkPeer> CaptureP2168BackendReceive(BatchedNetworkPeer const*);
    [[nodiscard]] NetworkPeer::DataStatus ReceiveP2168BackendFrame(
        BatchedNetworkPeer const*, std::string&, IngressSelection<BatchedNetworkPeer> const&) noexcept;
    [[nodiscard]] P2168BackendSendSelection SelectP2168BackendSend(NetworkSystem&, NetworkIdentifier const&) noexcept;
    [[nodiscard]] bool IsP2168BackendSendCurrent(
        NetworkSystem&, NetworkIdentifier const&, P2168BackendSendSelection const&) noexcept;
    [[nodiscard]] bool ArmP2168BackendSend(
        P2168BackendSendSelection const&, Packet const&, packet_adapters::P2168PreparedBusinessEgress const*) noexcept;
    void AbortP2168BackendSend(P2168BackendSendSelection const&) noexcept;
    void CommitP2168BackendSend(NetworkSystem&, NetworkIdentifier const&, P2168BackendSendSelection const&,
                                Packet const&, packet_adapters::P2168PreparedBusinessEgress const*) noexcept;

    void bindIngress(NetworkIdentifier const& source, std::shared_ptr<BatchedNetworkPeer> const& peer,
                     int protocol, std::uint64_t admission) noexcept;
    void observeIngress(BatchedNetworkPeer const* peer, std::string_view frame
    ) noexcept;

    [[nodiscard]] IngressSelection<BatchedNetworkPeer> BeginNativeClose(
        NetworkIdentifier const&, CallbackGate::Lease const&) noexcept;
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

    [[nodiscard]] RequestDisposition ArmP2168BackendSettings(
        NetworkIdentifier const&, NativeBootstrapHeader, std::shared_ptr<BatchedNetworkPeer> const&,
        std::uint64_t admission, IngressSelection<BatchedNetworkPeer>& captured);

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
        struct {
            P2168BackendPhase phase = P2168BackendPhase::Native;
            packet_adapters::P2193ResourceExchange packs;
            std::shared_ptr<packet_adapters::P2168BackendBusinessPublication> publication;
            std::uint64_t pendingStartGame = 0;
            std::uint64_t announcedRuntimeId = 0;
            bool settingsSent = false;
            bool packInfoSent = false;
            bool validationReadyForwarded = false;
            bool spawnSent = false;
        } reverse;
    };
    using IngressLedger = IngressConnections<BatchedNetworkPeer, IngressRecord>;
    std::mutex mIngressMutex;
    IngressLedger mIngressConnections;
    std::uint64_t mRequestAdmissionEpoch = 0; // Protected by mIngressMutex.
    [[nodiscard]] IngressRecord* FindP2168BackendSendLocked(P2168BackendSendSelection const&);
    std::shared_ptr<const std::string> mP2168TargetDefinitions; // Protected by mIngressMutex.
    std::thread::id mP2168BackendLevelThread; // Protected by mIngressMutex.
};

} // namespace magicstar
