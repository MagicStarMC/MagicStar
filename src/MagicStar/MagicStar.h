#pragma once
#include <variant>
#    include "MagicStar/PacketAdapters/P120/P618ResourcePacks.h"
#    include "MagicStar/PacketAdapters/P120/P622ResourcePacks.h"
#    include "MagicStar/PacketAdapters/P120/P630ResourcePacks.h"
#    include "MagicStar/PacketAdapters/P120/P649ResourcePacks.h"
#    include "MagicStar/PacketAdapters/P120/P662ResourcePacks.h"
#    include "MagicStar/Runtime/P120MainInventoryDisplayState.h"
#    include "MagicStar/Runtime/P120OlderChatIdentity.h"
#    include "MagicStar/Runtime/P662BootstrapState.h"
#    include "MagicStar/PacketAdapters/P120/P671ResourcePacks.h"
#    include "MagicStar/Runtime/P120NativeSpawnStage.h"
#    include "MagicStar/Runtime/P671ChatIdentity.h"
#    include "MagicStar/Runtime/P671MovementBudget.h"
#    include "MagicStar/Runtime/P671ReadOnlyTerrainSession.h"

#ifndef MAGICSTAR_P1001_LOGIN_CANARY_BUILD
#    define MAGICSTAR_P1001_LOGIN_CANARY_BUILD 0
#endif

#ifndef MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    define MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD 0
#endif

#include "MagicStar/Native/HookManager.h"
#include "MagicStar/ProtocolRegistry.h"
#include "MagicStar/Runtime/CallbackGate.h"
#include "MagicStar/Runtime/DisconnectDiagnostics.h"
#include "MagicStar/Runtime/IngressConnections.h"
#include "mc/common/SubClientId.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/connection/DisconnectFailReason.h"

#include <atomic>
#include <cstdint>
#include <exception>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD || MAGICSTAR_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/MovementPositionProbe.h"
#endif

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/PacketAdapters/P1001/P1001BodyPacket.h"
#    include "MagicStar/PacketAdapters/Common/LegacyInitialLoading.h"
#    include "MagicStar/PacketAdapters/P2168/P2168Item.h"
#    include "MagicStar/PacketAdapters/P2193/P2193Item.h"
#    include "MagicStar/PacketAdapters/P2193/P2193ResourcePacks.h"
#    include "MagicStar/Runtime/MinecartIdentities.h"
#    include "MagicStar/Runtime/P2168InventoryBootstrap.h"
#    include "MagicStar/Runtime/P2193CommandCatalog.h"
#    include "MagicStar/Runtime/P2193DimensionTransition.h"
#    include "MagicStar/Runtime/P2193SoundOutbox.h"
#    include "MagicStar/Runtime/P2193WorldPublication.h"
#    if MAGICSTAR_MANAGED_RAKNET_LAB
#        include "MagicStar/Runtime/P2259OffhandSwap.h"
#    endif
#    include "MagicStar/Runtime/RecipeDelivery.h"
#    include "MagicStar/Native/LegacyLogin.h"
#    include "MagicStar/Native/OfflineLogin.h"
#    include "MagicStar/Runtime/StartGameDelivery.h"
#    include "mc/network/NetworkPeer.h"
#    include <thread>
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
#    include "MagicStar/ConnectionProtocolRoutes.h"
#    include <array>
#    include <cstddef>
#    include <unordered_map>
#endif

class BatchedNetworkPeer;
class Level;
class LoginPacket;
class NetworkSystem;
class Packet;
class SetActorDataPacket;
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

class TranslationCache;
#if defined(MAGICSTAR_SHARED_WORLD)
namespace translation { class Session; struct Definitions; }
#endif

namespace native {
struct BroadcastTerrainReuse;
struct PacketSend;
}

namespace packet_adapters {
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
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD || MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    ForwardCanonicalCanary,
#endif
};

enum class NativeHookLifecycle {
    Inactive,
    Active,
    RemovalPending,
    Stopping,
};

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
enum class StageDiagnosticStage : std::size_t {
    NativeAuthSuccessCallbackEntry,
    NativeLoginValidationEntry,
    ServerToClientHandshakeSendCallUncorrelated,
    ClientToServerHandshakeHandleUncorrelated,
    PlayerConnectEventUncorrelated,
    Count,
};

enum class StageDiagnosticFault {
    Unset,
    AuthHookInstallFailure,
    ValidationHookInstallFailure,
    PlayerConnectListenerUnavailable,
    Invalid,
};

enum class P1001OutboundDisposition {
    PassOriginal,
    Convert,
    Reject,
};

// Temporary samples describe one recipient connection; none of these scalar values are logged.
struct RespawnBindingSample {
    std::uint64_t runtimeId = 0;
    std::array<float, 3> position{};
};
#endif

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
namespace packet_adapters {
class P2168RecipeCatalog;
class P975ItemBinding;
class P944ItemBinding;
class P662CatalogueBinding;
namespace detail {
template<class> class FlatLegacyCatalogueBinding;
struct P618CreativeProfile;
struct P622CreativeProfile;
struct P630CreativeProfile;
struct P649CreativeProfile;
}
using P618CatalogueBinding = detail::FlatLegacyCatalogueBinding<detail::P618CreativeProfile>;
using P622CatalogueBinding = detail::FlatLegacyCatalogueBinding<detail::P622CreativeProfile>;
using P630CatalogueBinding = detail::FlatLegacyCatalogueBinding<detail::P630CreativeProfile>;
using P649CatalogueBinding = detail::FlatLegacyCatalogueBinding<detail::P649CreativeProfile>;
enum class P649TerrainNetworkIds;
class P671InventoryDisplayBinding;
class P944InventoryWindow;
struct LegacyAimCatalog;
class P975RecipeCatalog;
struct P2168PreparedIngress;
enum class LegacyLevelEventStatus;
enum class P2168TelemetryStatus;
enum class P2193InventoryStatus;
}

struct P2193PreparedWorldPacket {
  packet_adapters::P2193WorldSendDisposition disposition = packet_adapters::P2193WorldSendDisposition::Reject;
  std::unique_ptr<packet_adapters::P1001BodyPacket> packet;
  P2193WorldPublication::Selection selection{};
  packet_adapters::P2193PreparedWorldPayload projected{};
};
enum class LatestStartGameDisposition {
  PassOriginal,
  Negotiating,
  Joining,
  Convert,
  Reject
};

using P2168InventoryState =
    P2168InventoryBootstrap<packet_adapters::P1001BodyPacket, packet_adapters::P2168ItemBinding>;
using P2168RecipeState = RecipeDelivery<packet_adapters::P1001BodyPacket, packet_adapters::P2168RecipeCatalog>;
using P975InventoryState = P2168InventoryBootstrap<packet_adapters::P1001BodyPacket, packet_adapters::P975ItemBinding>;
using P944InventoryState = P2168InventoryBootstrap<packet_adapters::P1001BodyPacket, packet_adapters::P944ItemBinding>;
using P2193InventoryState = P2168InventoryBootstrap<packet_adapters::P1001BodyPacket, packet_adapters::P2193ItemBinding>;
using P975RecipeState = RecipeDelivery<packet_adapters::P1001BodyPacket, packet_adapters::P975RecipeCatalog>;
using P2193RecipeState = RecipeDelivery<packet_adapters::P1001BodyPacket, packet_adapters::P2193RecipeCatalog>;
using P2193SoundDelivery = P2193SoundOutbox<packet_adapters::P1001BodyPacket>;

struct LatestConnectionSelection : IngressSelection<BatchedNetworkPeer> {
    LatestStartGameDisposition disposition = LatestStartGameDisposition::PassOriginal;
    bool observeJoinSends = false;
    std::shared_ptr<const packet_adapters::P2168ItemBinding> item_binding;
    P975InventoryState::BindingPtr p975_item_binding;
    P944InventoryState::BindingPtr p944_item_binding;
    std::uint64_t recipientRuntimeId = 0;

    [[nodiscard]] bool matchesRoute(LatestConnectionSelection const& captured) const {
        return disposition == captured.disposition && protocol == captured.protocol &&
               sequence == captured.sequence && connection_identity == captured.connection_identity &&
               SameIngressPeer(peer, captured.peer);
    }
};

struct AuthenticatedPlayerIdentity {
  std::string uuid;
  std::uint64_t runtime_id;
  bool operator==(AuthenticatedPlayerIdentity const&) const = default;
};

struct P2168IngressSelection {
  LatestConnectionSelection connection;
  std::optional<std::uint64_t> player_runtime_id;
  std::optional<std::int64_t> player_unique_id;
  std::optional<AuthenticatedPlayerIdentity> authenticated_player;
  std::thread::id simulation_thread;
};

struct P2193InventoryIngressSelection {
  LatestConnectionSelection connection;
  P2193WorldPublication::Binding item_binding;
  AuthenticatedPlayerIdentity player;
  std::thread::id simulation_thread;
};

struct P2193PreparedInventoryIngress {
  packet_adapters::P2193InventoryStatus status;
  std::string frame;
  std::exception_ptr assembly_error;
};

enum class P2168DisconnectRoute { Transport, Player };

struct P2168DisconnectRequest {
    std::weak_ptr<BatchedNetworkPeer> peer;
    std::uint64_t sequence;
    SessionIdentity identity;
    std::shared_ptr<const NetworkIdentifier> source;
    P2168DisconnectRoute route;
    int protocol;
};
#endif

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
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
                                      ,
                                      LatestConnectionSelection& captured
#endif
    );

    void bindIngress(NetworkIdentifier const& source, std::shared_ptr<BatchedNetworkPeer> const& peer,
                     int protocol, std::uint64_t admission) noexcept;
    void observeIngress(BatchedNetworkPeer const* peer, std::string_view frame
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
                        , LatestConnectionSelection const& captured
#endif
    ) noexcept;

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    NetworkPeer::DataStatus prepareLatestIngressFrame(
        BatchedNetworkPeer const* peer, std::string& frame,
        LatestConnectionSelection const& captured,
        packet_adapters::InventoryRequestObservation*) noexcept;
    [[nodiscard]] bool completeOfflinePlayerChat(LatestConnectionSelection const&, std::string& frame) noexcept;
    bool processLatestLogin(NetworkIdentifier const& source,
                            std::optional<NativeBootstrapHeader> header,
                            LatestConnectionSelection& captured) noexcept;
    void bindDecodedLogin(LatestConnectionSelection const&, Packet const&);
    std::optional<native::LegacyIdentity> takeVerifiedLogin(NetworkIdentifier const&, Packet const&);
    std::optional<native::LegacyIdentity> takeOfflineLogin(NetworkIdentifier const&, Packet const&);
    native::OfficialProfile resolveOfficialLogin(NetworkIdentifier const&, Packet const&, std::string const& xuid);
    bool IsLatestLoginProtocolReady(int protocol) const;
    bool IsLatestWorldProtocolReady(int protocol) const;
#if defined(MAGICSTAR_SHARED_WORLD)
    bool sendSharedWorld(NetworkIdentifier const&, Packet const&, SubClientId,
                         LatestConnectionSelection const&, native::PacketSend const&);
#endif
    bool IsLatestLoginCurrent(LatestConnectionSelection const&,
                              LatestLoginState);
    bool AcceptP2193ServerSend(LatestConnectionSelection const&, packet_adapters::P2193ServerSend, std::string_view);
    bool CanOmitP2193Registration(LatestConnectionSelection const&);
    std::optional<std::uint64_t> P2193PlayNotificationRuntime(
        LatestConnectionSelection const&, MinecraftPacketIds);
    P2193SoundDelivery::Decision QueueP2193Sound(
        LatestConnectionSelection const&, Packet const&, packet_adapters::P2193SoundPacket);
    P2193SoundDelivery::PacketPtr NextP2193Sound(LatestConnectionSelection const&);
    void SendP2193DimensionChange(
        NetworkIdentifier const&, Packet const&, SubClientId, LatestConnectionSelection const&,
        P2193DimensionChange, native::PacketSend const&);
    void SendP2193Recipes(
        NetworkIdentifier const&, Packet const&, SubClientId,
        LatestConnectionSelection const&, native::PacketSend const&);
    void SendP2193CommandMetadata(
        NetworkIdentifier const&, Packet const&, SubClientId, LatestConnectionSelection const&,
        MinecraftPacketIds, native::PacketSend const&);
    void SendP2193WorldPacket(
        NetworkIdentifier const&, Packet const&, SubClientId, LatestConnectionSelection const&,
        packet_adapters::P2193WorldRoute, native::BroadcastTerrainReuse,
        native::PacketSend const&);
    void FinishNativeClose(IngressSelection<BatchedNetworkPeer> const&) noexcept;
    bool BlocksInactiveLegacyIngress(NetworkIdentifier const&) noexcept;
    bool BlocksInactiveLegacyIngress(BatchedNetworkPeer const*) noexcept;
    LatestConnectionSelection CaptureLatestIngressSelection(
        BatchedNetworkPeer const*, bool& observeFirstFrame, std::string_view& pendingLoadingEnd);
#    if MAGICSTAR_MANAGED_RAKNET_LAB
    static std::optional<P2259OffhandSwap::Hands> CaptureP2259Hands(
        AuthenticatedPlayerIdentity const&, SessionIdentity const&) noexcept;
    bool TakeP2259OffhandTransaction(LatestConnectionSelection const&, std::string& frame) noexcept;
#    endif
    void RejectLatestIngressSelection(
        LatestConnectionSelection const&) noexcept;
    LatestConnectionSelection SelectLatestConnection(NetworkIdentifier const&);
    [[nodiscard]] NativeBroadcastPeer<BatchedNetworkPeer> CaptureNativeBroadcast(
        std::shared_ptr<BatchedNetworkPeer> const&, LatestConnectionSelection const&) noexcept;
    bool IsLatestConnectionCurrent(NetworkIdentifier const&, LatestConnectionSelection const&);
    bool IsP2168BootstrapAnnouncementCurrent(
        NetworkIdentifier const&, LatestConnectionSelection const&);
    void SendP2168StartGame(
        NetworkIdentifier const&, Packet const&, SubClientId,
        LatestConnectionSelection const&, native::PacketSend const&);
    void SendP1001StartGame(
        NetworkIdentifier const&, Packet const&, SubClientId,
        LatestConnectionSelection const&, native::PacketSend const&);
    void SendP2168ItemRegistry(
        NetworkIdentifier const&, Packet const&, SubClientId,
        LatestConnectionSelection const&, native::PacketSend const&);
    P2168InventoryDelivery PrepareP2168InventoryPacket(
        NetworkIdentifier const&, Packet const&, LatestConnectionSelection const&,
        std::uint32_t packet_id, std::string&& native, std::string& target);
    void SendP2168Recipes(
        NetworkIdentifier const&, Packet const&, SubClientId,
        LatestConnectionSelection const&, native::PacketSend const&);
    void observeLatestJoinSend(LatestConnectionSelection const&, MinecraftPacketIds) noexcept;
    [[nodiscard]] bool MixedBlockObservationEnabled() const noexcept;
    [[nodiscard]] bool InventoryObservationEnabled() const noexcept;
    [[nodiscard]] std::optional<LatestConnectionSelection> CaptureNativeInventoryFeedback(
        NetworkSystem&, NetworkIdentifier const&) noexcept;
    [[nodiscard]] bool IsNativeInventoryObservationCurrent(LatestConnectionSelection const&) noexcept;
    [[nodiscard]] bool InventoryRequestBodyObservationEnabled() const noexcept;
    [[nodiscard]] IngressSelection<BatchedNetworkPeer> CaptureNativeInventoryObservation(
        BatchedNetworkPeer const*) noexcept;
    void ObserveInventoryRequestBodies(IngressSelection<BatchedNetworkPeer> const&,
                                       std::string_view sourceBody, std::string_view nativeFrame) noexcept;
    void ObserveInventoryRequests(LatestConnectionSelection const&,
                                  packet_adapters::InventoryRequestObservation const&) noexcept;
    void ObserveInventoryResponses(LatestConnectionSelection const&,
                                   packet_adapters::InventoryResponseObservation const&) noexcept;
    void ObserveInventoryUpdate(LatestConnectionSelection const&, MinecraftPacketIds,
                                std::string_view) noexcept;
    void ObserveInventoryUpdate(LatestConnectionSelection const&, MinecraftPacketIds,
                                packet_adapters::InventoryUpdateObservation const&) noexcept;
    void ObserveP2168Telemetry(LatestConnectionSelection const&, packet_adapters::P2168TelemetryStatus) noexcept;
    void ObserveP2168FilteredLevelEvent(
        LatestConnectionSelection const&, packet_adapters::LegacyLevelEventStatus, std::string_view) noexcept;
    void MarkLegacySpawnForwarded(LatestConnectionSelection const&) noexcept;
    [[nodiscard]] bool CanSendLegacyDataDrivenUi(LatestConnectionSelection const&);
    bool PublishDisplayActor(LatestConnectionSelection const&, std::int64_t unique_id,
                             std::uint64_t runtime_id, std::string_view actor_type);
    MinecartIdentities::Identity CaptureDisplayMinecart(LatestConnectionSelection const&, SetActorDataPacket const&);
    bool IsDisplayMinecartCurrent(LatestConnectionSelection const&, MinecartIdentities::Identity const&);
    void RemoveDisplayMinecart(LatestConnectionSelection const&, std::int64_t unique_id);
    void ClearDisplayMinecarts(LatestConnectionSelection const&);
    bool SkipP2168UnadaptedEgress(LatestConnectionSelection const&, MinecraftPacketIds);
    bool CanSendP2168EditorNetwork(LatestConnectionSelection const&);
    bool CanSendP1001Play(LatestConnectionSelection const&);
    void SendLegacyAimAssist(NetworkIdentifier const&, Packet const&, SubClientId,
                             LatestConnectionSelection const&, native::PacketSend const&);
    void SendP975Packet(NetworkIdentifier const&, Packet const&, SubClientId,
                        LatestConnectionSelection const&, native::PacketSend const&);
    void SendP944Packet(NetworkIdentifier const&, Packet const&, SubClientId,
                        LatestConnectionSelection const&, native::PacketSend const&);
    bool TrySendP120InitialRespawn(NetworkIdentifier const&, Packet const&, SubClientId,
                                   LatestConnectionSelection const&, native::PacketSend const&);
    void SendP618Or622Packet(NetworkIdentifier const&, Packet const&, SubClientId,
                        LatestConnectionSelection const&, native::PacketSend const&);
    void SendP630Packet(NetworkIdentifier const&, Packet const&, SubClientId,
                        LatestConnectionSelection const&, native::PacketSend const&);
    void SendP649Packet(NetworkIdentifier const&, Packet const&, SubClientId,
                        LatestConnectionSelection const&, native::PacketSend const&);
    void SendP662Packet(NetworkIdentifier const&, Packet const&, SubClientId,
                        LatestConnectionSelection const&, native::PacketSend const&);
    void SendP671Packet(NetworkIdentifier const&, Packet const&, SubClientId,
                        LatestConnectionSelection const&, native::PacketSend const&);
    void SendP2259Packet(NetworkIdentifier const&, Packet const&, SubClientId,
                         LatestConnectionSelection const&, native::PacketSend const&);
    void rejectLatestStartGame(NetworkIdentifier const&, SubClientId, LatestConnectionSelection const&) noexcept;
#endif

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    bool processLogin(NetworkIdentifier const& source, std::shared_ptr<LoginPacket> const& packet);
    void noteRespawnBinding(NetworkIdentifier const&, MinecraftPacketIds, std::string_view, SubClientId) noexcept;
    void observeRespawnReady(NetworkIdentifier const&, Packet const&, SubClientId) noexcept;
    [[nodiscard]] P1001OutboundDisposition outboundDisposition(NetworkIdentifier const& source);
    void rejectP1001Outbound(NetworkIdentifier const& source, SubClientId recipientSubId);
    [[nodiscard]] bool shouldAdaptOutbound(MinecraftPacketIds id) const;
    [[nodiscard]] bool processP1001InboundFrame(NetworkIdentifier const& source, std::string& packetFrame);
    void recordStage(char const* stage, NetworkIdentifier const& source);
    void recordStageDiagnostic(StageDiagnosticStage stage);
#endif

    [[nodiscard]] IngressSelection<BatchedNetworkPeer> BeginNativeClose(
        NetworkIdentifier const&, CallbackGate::Lease const&, Connection::DisconnectFailReason) noexcept;
    void onServerTick(ll::event::ServerLevelTickEvent& event);

private:
    void onPlayerConnect(ll::event::PlayerConnectEvent& event);
    bool installHooks();
    bool removeRuntimeListeners();
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    bool uninstallHistoricalHooks();
#endif
    void stopRuntimeAdmission(CallbackGate::Generation) noexcept;
    void revokeAdmissionsLocked() noexcept;
    void clearRuntimeState();
    // The caller holds mIngressMutex when committing a request admission.
    [[nodiscard]] bool IsRequestAdmissionCurrentLocked(std::uint64_t admission) const;
    [[nodiscard]] std::optional<SessionInsertResult> BeginRequestSession(
        const SessionIdentity& identity, int protocol, std::uint64_t admission);
    void PurgeExpiredIngressLocked();
    void RetireIngressIdentityLocked(SessionIdentity const& identity);

#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    template <typename NativeHook>
    bool tryUnhook(char const* failureToken, char const* exceptionToken);
#endif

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
        std::optional<DisconnectDiagnostics::Time> boundAt = DisconnectDiagnostics::Clock::now();
        bool firstFrameObserved = false;
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
        LatestLoginState loginState = LatestLoginState::None;
        std::shared_ptr<native::VerifiedLogin> verifiedLogin;
        std::shared_ptr<native::OfflineLogin> offlineLogin;
        struct ChatIdentity {
            std::string author, xuid;
        };
        std::optional<ChatIdentity> offlineChat;
        Packet const* decodedLogin = nullptr;
#if defined(MAGICSTAR_SHARED_WORLD)
        std::shared_ptr<translation::Session> sharedWorld;
#endif
        std::shared_ptr<const NetworkIdentifier> disconnect_source;
        unsigned discarded_frame_observations = 0;
        bool prediction_observed = false;
        unsigned telemetry_outcomes_observed = 0;
        unsigned filtered_level_event_observations = 0;
        unsigned unadapted_egress_observations = 0;
        packet_adapters::P2193ResourceExchange p2193_resources;
        P2193WorldPublication p2193_world;
        P2193InventoryState p2193_inventory;
        P2193RecipeState p2193_recipes;
        bool spawnForwarded = false;
        P2193CommandCatalog p2193_command_catalog;
        std::optional<P2193SoundDelivery> p2193_sound_outbox;
        P2168InventoryState p2168_inventory;
        P975InventoryState p975_inventory;
        P975RecipeState p975_recipes;
        P944InventoryState p944_inventory;
        std::shared_ptr<const packet_adapters::P944InventoryWindow> p944_window;
        std::shared_ptr<const packet_adapters::LegacyAimCatalog> aimCatalog;
        std::uint64_t cameraPresetRevision = 0;
        std::uint32_t cameraPresetCount = 0;
        packet_adapters::LegacyInitialLoading initialLoading;
        packet_adapters::P618PackExchange p618ResourcePacks;
        packet_adapters::P622PackExchange p622ResourcePacks;
        // An ingress record has one immutable protocol. Only the proven
        // shared 618/622 lifecycle uses these per-generation receipts.
        enum class P618Or622DirectoryPhase : std::uint8_t { Pending, Sending, Submitted };
        P618Or622DirectoryPhase p618Or622ActorDirectory = P618Or622DirectoryPhase::Pending;
        P618Or622DirectoryPhase p618Or622BiomeDirectory = P618Or622DirectoryPhase::Pending;
        bool p618Or622HashedStartGamePairSubmitted = false;
        const packet_adapters::P618CatalogueBinding* p618Catalogue = nullptr;
        const packet_adapters::P622CatalogueBinding* p622Catalogue = nullptr;
        bool p618Or622NativeRegistryObserved = false;
        // One retained peer has exactly one early-family protocol/catalogue.
        P120MainInventoryDisplayState p120EarlyMainInventory;
        P120NativeSpawnStage p120Pre662Spawn;
        P120ReadOnlyTerrainSession p120ShortReadOnlyTerrain; // 622/630, immutable per record.
        P671MovementBudget p120Pre662MovementBudget;
        std::optional<P120OlderChatIdentity> p120OlderChatIdentity;
        bool p120OlderChatIdentityObserved = false;
        std::chrono::steady_clock::time_point p120OlderNextChat{};
        P618Or622DirectoryPhase p618Or622CreativeCatalogue = P618Or622DirectoryPhase::Pending;
        bool p618Or622LevelChunkSubmitted = false;
        bool p618Or622RequestColumnSubmitted = false;
        bool p618Or622SubChunkRequestForwarded = false;
        packet_adapters::P630PackExchange p630ResourcePacks;
        enum class P630DirectoryPhase : std::uint8_t { Pending, Sending, Submitted };
        P630DirectoryPhase p630ActorDirectory = P630DirectoryPhase::Pending;
        P630DirectoryPhase p630BiomeDirectory = P630DirectoryPhase::Pending;
        bool p630HashedStartGamePair = false;
        const packet_adapters::P630CatalogueBinding* p630Catalogue = nullptr;
        bool p630NativeRegistryObserved = false;
        P120MainInventoryDisplayState p630MainInventory;
        P630DirectoryPhase p630CreativeCatalogue = P630DirectoryPhase::Pending;
        bool p630LevelChunkSubmitted = false;
        bool p630RequestColumnSubmitted = false;
        bool p630SubChunkRequestForwarded = false;
        packet_adapters::P649PackExchange p649ResourcePacks;
        enum class P649DirectoryPhase : std::uint8_t { Pending, Sending, Submitted };
        P649DirectoryPhase p649ActorDirectory = P649DirectoryPhase::Pending;
        P649DirectoryPhase p649BiomeDirectory = P649DirectoryPhase::Pending;
        std::optional<packet_adapters::P649TerrainNetworkIds> p649TerrainMode;
        P120ReadOnlyTerrainSession p649ReadOnlyTerrain;
        bool p649LevelChunkSubmitted = false;
        const packet_adapters::P649CatalogueBinding* p649Catalogue = nullptr;
        bool p649NativeRegistryObserved = false;
        P120MainInventoryDisplayState p649MainInventory;
        P649DirectoryPhase p649CreativeCatalogue = P649DirectoryPhase::Pending;
        packet_adapters::P662PackExchange p662ResourcePacks;
        P662BootstrapState p662Bootstrap;
        P120ReadOnlyTerrainSession p662ReadOnlyTerrain;
        P671MovementBudget p662MovementBudget; // Same limits, separate current-generation state.
        const packet_adapters::P662CatalogueBinding* p662Catalogue = nullptr;
        P120NativeSpawnStage p671TerrainWitness;
        packet_adapters::P671PackExchange p671ResourcePacks;
        bool p671ActorDirectorySent = false;
        bool p671BiomeDirectorySent = false;
        bool p671LevelChunkSent = false;
        bool p671PlayerSpawnSent = false;
        bool p671InitialisedForwarded = false;
        bool p671NativeInitialized = false; // Observed from the real Player on its level tick.
        P671MovementBudget p671MovementBudget;
        std::optional<P671ChatIdentity> p671ChatIdentity;
        std::chrono::steady_clock::time_point p671NextChat{};
        const packet_adapters::P671InventoryDisplayBinding* p671InventoryDisplay = nullptr;
        bool p671ServerGeneratedHashesSubmitted = false;
        P671ReadOnlyTerrainSession p671ReadOnlyTerrain;
        bool p671LeafPreview = false;
        bool p671PlantPreview = false;
        bool p671PrimaryHeightPreview = false;
        bool p671ExplicitRenderPrimaryPreview = false;
        bool p671ExactWaterOverlayPreview = false;
        P2168RecipeState p671_recipes; // Shared bounded delivery; this session publishes only 671 names.
        std::uint64_t p671RecipeDeliveryRevision = 0;
        std::uint64_t p671MainInventoryRevision = 0;
        bool p671MainInventoryPublished = false;
        P975RecipeState p944_recipes;
        P2168RecipeState p2168_p2259_recipes;
        MinecartIdentities display_minecarts;
        bool movementFrameObserved = false;
#    if MAGICSTAR_MANAGED_RAKNET_LAB
        P2259OffhandSwap offhandSwap;
#    endif
        bool startGameForwarded = false;
        std::uint64_t startGameRuntimeId = 0;
        std::optional<std::int64_t> startGamePlayerUniqueId;
        std::optional<P2168StartGameReservation> pending_start_game;
        std::uint64_t startGameTicket = 0;
        bool startGameFailed = false;
        std::optional<AuthenticatedPlayerIdentity> authenticated_player;
        std::optional<std::uint64_t> loadingEndTick;
        bool initialPositionReported = false;
        std::uint8_t joinSendObservations = 0;
        bool blockDefinitionsObserved = false;
        std::uint8_t inventoryObservations = 0;
        struct AttackHealth {
            std::uint64_t runtimeId;
            std::int64_t uniqueId;
            std::uint64_t tick;
            int health;
        };
        std::uint64_t attackRuntimeId = 0;
        std::uint64_t attackInputTick = 0;
        std::optional<AttackHealth> attackHealth;
        std::uint8_t attackObservations = 0;
#endif
    };
    using IngressLedger = IngressConnections<BatchedNetworkPeer, IngressRecord>;
    std::mutex mIngressMutex;
    IngressLedger mIngressConnections;
    DisconnectDiagnostics mDisconnectDiagnostics;
    std::uint64_t mRequestAdmissionEpoch = 0; // Protected by mIngressMutex.
#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
    void configureTranslationCache(int budgetMiB);
    bool IsCurrentLegacyWorldSelection(NetworkIdentifier const&, LatestConnectionSelection const&);
    std::shared_ptr<TranslationCache> mTranslationCache;
#if defined(MAGICSTAR_SHARED_WORLD)
    std::shared_ptr<const translation::Definitions> mWorldDefinitions;
    bool loadSharedDefinitions();
    std::shared_ptr<translation::Session> prepareSharedWorld(int protocol);
    NetworkPeer::DataStatus receiveSharedWorld(LatestConnectionSelection const&,
        std::shared_ptr<translation::Session> const&, std::string&);
#endif
    void PublishLatestPlayerConnect(
        LatestConnectionSelection const&, std::optional<AuthenticatedPlayerIdentity>);
    bool armLatestLogin(SessionIdentity const& identity,
                        std::shared_ptr<BatchedNetworkPeer> const& peer,
                        int expected_protocol, std::uint64_t admission,
                        LatestConnectionSelection& captured);
    void noteLatestMovementInput(BatchedNetworkPeer const* peer, std::uint64_t sequence) noexcept;
    void sampleLatestPositions(Level& level, std::uint64_t tick) noexcept;
#    if MAGICSTAR_MANAGED_RAKNET_LAB
    void refreshP2259Inventory(SessionIdentity const&, std::uint64_t tick) noexcept;
#    endif
#if defined(MAGICSTAR_MIXED_NATIVE_LANES) && MAGICSTAR_MIXED_NATIVE_LANES
    void sampleMixedPlayers(Level& level, std::uint64_t tick) noexcept;
#endif
    void observeLatestAttack(ll::event::PlayerAttackEvent& event) noexcept;
    std::atomic_bool mLegacySelfSigned{false};
    std::atomic_bool mLatestLoginReady{false};
    std::atomic_bool mP2193LoginReady{false};
    std::atomic_bool mP2259BootstrapReady{false};
    // The protocol route takes ownership of the lock for the captured record.
    NetworkPeer::DataStatus PrepareP2193Ingress(
        IngressRecord&, LatestConnectionSelection const&, std::string&,
        std::optional<std::uint32_t> header, std::size_t bodyOffset,
        std::unique_lock<std::mutex>, packet_adapters::InventoryRequestObservation*);
    // The caller holds mIngressMutex while selecting or checking the snapshot.
    std::optional<P2193InventoryIngressSelection> SelectP2193InventoryIngress(
        LatestConnectionSelection const&, IngressRecord const&);
    IngressRecord* FindCurrentP2193InventoryInputLocked(P2193InventoryIngressSelection const&);
    P2193PreparedInventoryIngress PrepareP2193InventoryIngress(
        P2193InventoryIngressSelection const&, MinecraftPacketIds,
        std::string const& frame, std::size_t body_offset,
        packet_adapters::P2193NumericItemResolver, packet_adapters::P2168NamedItemResolver,
        packet_adapters::InventoryRequestObservation*);
    NetworkPeer::DataStatus CommitP2193InventoryIngress(
        P2193InventoryIngressSelection const&, MinecraftPacketIds,
        P2193PreparedInventoryIngress&, std::string& frame);
    NetworkPeer::DataStatus PrepareP2168Ingress(
        IngressRecord&, LatestConnectionSelection const&, std::shared_ptr<BatchedNetworkPeer>,
        std::string&, std::unique_lock<std::mutex>, packet_adapters::InventoryRequestObservation*) noexcept;
    bool IsCurrentP2168InventoryInputLocked(P2168IngressSelection const&, IngressRecord const&);
    NetworkPeer::DataStatus PrepareP975Ingress(P2168IngressSelection const&, std::string&);
    NetworkPeer::DataStatus PrepareP944Ingress(P2168IngressSelection const&, std::string&);
    NetworkPeer::DataStatus PrepareP2168IngressFrame(P2168IngressSelection const&, std::string&,
                                                    packet_adapters::InventoryRequestObservation*) noexcept;
    NetworkPeer::DataStatus CommitP2168IngressFrame(
        P2168IngressSelection const&, std::uint32_t packet_id,
        packet_adapters::P2168PreparedIngress&, std::string&);
    NetworkPeer::DataStatus PrepareP1001Ingress(
        IngressRecord&, LatestConnectionSelection const&, const std::shared_ptr<BatchedNetworkPeer>&,
        std::string&, std::optional<std::uint32_t> header, std::size_t bodyOffset,
        std::unique_lock<std::mutex>);
    struct P1001InputSnapshot {
        std::uint64_t announced_runtime_id;
        std::thread::id simulation_thread;
        bool world_ready;
    };
    NetworkPeer::DataStatus PrepareP1001InputFrame(
        LatestConnectionSelection const&, P1001InputSnapshot const&, std::uint32_t header,
        std::string&) noexcept;
    P2193PreparedWorldPacket PrepareP2193WorldPacket(
        LatestConnectionSelection const&, Packet const&, packet_adapters::P2193WorldRoute,
        native::BroadcastTerrainReuse);
    packet_adapters::P2193WorldSendDisposition CommitP2193WorldPacket(
        LatestConnectionSelection const&, packet_adapters::P2193WorldRoute,
        Packet const&, P2193PreparedWorldPacket&, P2193WorldPublication::Draft&);
    [[nodiscard]] bool FlushP2193Inventory(
        NetworkIdentifier const&, SubClientId, LatestConnectionSelection const&, native::PacketSend const&);
    packet_adapters::P2193WorldSendDisposition ReserveP2193SpawnSend(LatestConnectionSelection const&);
    void ReleaseP2193SpawnSend(LatestConnectionSelection const&) noexcept;
    P2168StartGameSend ReserveP2168StartGame(
        NetworkIdentifier const&, LatestConnectionSelection const&,
        P2168StartGameReservation&);
    struct P662ServerGeneratedHashPublication {
        const packet_adapters::P662CatalogueBinding* catalogue;
        bool readOnlyOverworldPreview = false;
    };
    struct P120EarlyStartGamePublication {
        enum class Profile : std::uint8_t { P618HashedPair, P622HashedPair };
        Profile profile;
        const packet_adapters::P618CatalogueBinding* p618Catalogue = nullptr;
        const packet_adapters::P622CatalogueBinding* p622Catalogue = nullptr;
        bool readOnlyOverworldPreview = false;
    };
    struct P630ServerGeneratedHashPublication {
        const packet_adapters::P630CatalogueBinding* catalogue;
        bool readOnlyOverworldPreview = false;
    };
    struct P649StartGamePublication {
        packet_adapters::P649TerrainNetworkIds mode;
        const packet_adapters::P649CatalogueBinding* catalogue;
        bool readOnlyOverworldPreview = false;
    };
    struct P671ServerGeneratedHashPublication {
        const packet_adapters::P671InventoryDisplayBinding* inventory;
        bool readOnlyOverworldLeaf = false;
        bool readOnlyOverworldPlants = false;
        bool keepOverworldPrimaryHeight = false;
        bool keepOverworldPrimaryWithExplicitRender = false;
        bool allowOverworldExactWaterOverlay = false;
    };
    using P120Publication = std::variant<std::monostate, P120EarlyStartGamePublication,
        P630ServerGeneratedHashPublication, P649StartGamePublication,
        P662ServerGeneratedHashPublication, P671ServerGeneratedHashPublication>;
    void CompleteP2168StartGame(
        NetworkIdentifier const&, LatestConnectionSelection const&,
        P2168StartGameReservation const&, StartGameDelivery,
        P120Publication publication = {}) noexcept;
    void markLatestStartGameForwarded(
        NetworkIdentifier const& source, LatestConnectionSelection const& expected,
        P2168StartGameIdentity player, SubClientId recipientSubId
    ) noexcept;
    void observeLatestBlockDefinitions(NetworkIdentifier const&, LatestConnectionSelection const&, StartGamePacket const&) noexcept;
    bool BeginP2168ItemRegistrySend(NetworkIdentifier const&, LatestConnectionSelection const&);
    P2168InventoryDelivery RouteP2168EarlyInventory(
        NetworkIdentifier const&, LatestConnectionSelection const&, packet_adapters::P2168InventoryStatus,
        std::unique_ptr<packet_adapters::P1001BodyPacket>&, std::shared_ptr<const packet_adapters::P2168ItemBinding>&);
    P2168InventoryState::RegistrySendStep AdvanceP2168ItemRegistrySend(
        NetworkIdentifier const&, LatestConnectionSelection const&, P2168InventoryState::BindingPtr const&);
    RecipeRoute RouteP2168RecipeSend(
        NetworkIdentifier const&, LatestConnectionSelection const&,
        RecipeTraffic, P2168RecipeState::PendingPacket&, P2168RecipeState::Catalog&);
    bool AdvanceP2168RecipeSend(
        NetworkIdentifier const&, LatestConnectionSelection const&, P2168RecipeState::Catalog,
        P2168RecipeState::PendingPacket&, P2168RecipeState::Catalog&);
    P2193WorldPublication::Selection SelectP2193RecipeSend(
        LatestConnectionSelection const&, packet_adapters::P2193WorldRoute);
    RecipeRoute RouteP2193RecipeSend(
        LatestConnectionSelection const&, P2193WorldPublication::Binding const&, RecipeTraffic,
        P2193RecipeState::PendingPacket&, P2193RecipeState::Catalog&);
    bool AdvanceP2193RecipeSend(
        LatestConnectionSelection const&, P2193WorldPublication::Binding const&, P2193RecipeState::Catalog,
        P2193RecipeState::PendingPacket&, P2193RecipeState::Catalog&);
    void MarkLatestClosing(IngressRecord&, LatestConnectionSelection const&,
                           std::optional<P2168DisconnectRoute> = std::nullopt);
    IngressIdentityStatus CheckP2168DisconnectLocked(IngressSelection<BatchedNetworkPeer> const&);
    void DisconnectP2168Peer(P2168DisconnectRequest) noexcept;
    std::vector<P2168DisconnectRequest> mP2168Disconnects;
    // Caller holds mIngressMutex through the associated phase transition.
    IngressRecord* FindLatestLoginRecord(LatestConnectionSelection const&, LatestLoginState);
    // Requires mIngressMutex; shares generation and readiness checks for both transitions.
    IngressRecord* FindP2168RegistrySendRecord(SessionIdentity const&, LatestConnectionSelection const&);
    IngressRecord* FindLegacyWorldRecord(SessionIdentity const&, LatestConnectionSelection const&);
    std::atomic_bool mP975BootstrapReady{false};
    std::atomic_bool mP944BootstrapReady{false};
    IngressRecord* FindP618Or622PackRecordLocked(LatestConnectionSelection const&);
    bool HasP618Or622AuthenticatedWorldLocked(IngressRecord const&);
    IngressRecord* FindP630PackRecordLocked(LatestConnectionSelection const&);
    bool HasP630AuthenticatedWorldLocked(IngressRecord const&);
    bool HasP120Pre662AuthenticatedWorldLocked(IngressRecord const&);
    bool HasP120InitialRespawnWorldLocked(IngressRecord const&);
    bool HasP120Pre662NativeMovementLocked(IngressRecord const&);
    bool HasP120OlderNativeChatWorldLocked(IngressRecord const&);
    IngressRecord* FindP649PackRecordLocked(LatestConnectionSelection const&);
    bool HasP649AuthenticatedWorldLocked(IngressRecord const&);
    IngressRecord* FindP662PackRecordLocked(LatestConnectionSelection const&);
    bool HasP662AuthenticatedWorldLocked(IngressRecord const&);
    bool HasP662NativeMovementLocked(IngressRecord const&);
    IngressRecord* FindP671PackRecordLocked(LatestConnectionSelection const&);
    bool HasP671AuthenticatedWorldLocked(IngressRecord const&);
    bool HasP671NativeMovementLocked(IngressRecord const&);
    std::atomic_uint mP120BootstrapReady{0};
    std::atomic_bool mP924BootstrapReady{false};
    std::atomic_uint mP121BootstrapReady{0};
    std::atomic_bool mP2168BootstrapReady{false};
    std::atomic_bool mLatestStartGameReady{false};
    MovementPositionProbe mLatestMovementProbe;
    std::atomic_bool mLatestMovementProbeEnabled{false};
    std::atomic_uint64_t mLatestPositionTick{0};
    std::thread::id mLatestLevelThread; // Protected by mIngressMutex, observed from actual level ticks.
#endif
#if MAGICSTAR_P1001_LOGIN_CANARY_BUILD
    ConnectionProtocolRoutes                              mProtocolRoutes;
    std::mutex                                            mRouteAdmissionMutex;
    [[nodiscard]] bool validateLoginCanaryAbi();
    [[nodiscard]] bool validateStartGameAdapterAbi();
    [[nodiscard]] bool validateBlockStateHashAbi();
    [[nodiscard]] bool validateBiomeAdapterAbi();
    [[nodiscard]] bool validateBossEventAdapterAbi();
    [[nodiscard]] bool validateGraphicsAdapterAbi();
    [[nodiscard]] bool validateAttributeLayerAdapterAbi();
    void verifyOutboundSnapshot(NetworkIdentifier const& source);
    void noteMovementInput(SessionIdentity const& identity);
    void sampleMovementPositions(Level& level);
    [[nodiscard]] bool validateChunkRequestAdapterAbi();
    [[nodiscard]] bool validateChunkDeliveryAbi();
    [[nodiscard]] bool validateSubChunkStorageAbi();
    [[nodiscard]] bool validateClientCacheAdapterAbi();
    [[nodiscard]] bool validatePredictionAdapterAbi();
    [[nodiscard]] bool validateDiagnosticsAdapterAbi();
    [[nodiscard]] bool validateInventoryAdapterAbi();
    [[nodiscard]] bool validateInventorySlotAbi();
    [[nodiscard]] bool validateNonAirItemAdapterAbi();
    [[nodiscard]] bool validateSoundAdapterAbi();
    [[nodiscard]] bool validateTransactionAdapterAbi();
    [[nodiscard]] bool validatePlayerAuthInputAdapterAbi();
    [[nodiscard]] bool bindNegotiatedProtocol(SessionIdentity const& identity, int protocol,
                                              std::uint64_t admission);
    void uninstallStageDiagnosticHooks();
    std::atomic_bool                                      mLoginCanaryReady{false};
    bool                                                  mLoginHookInstalled = false;
    std::atomic_bool                                      mStartGameAdapterReady{false};
    bool                                                  mOutboundSendHookInstalled = false;
    std::atomic_bool                                      mInventoryAdapterReady{false};
    std::atomic_bool                                      mSoundAdapterReady{false};
    std::atomic_bool                                      mTransactionAdapterReady{false};
    std::atomic_bool                                      mPlayerAuthInputAdapterReady{false};
    struct RespawnBindingRecord {
        std::string connectionToken;
        std::uint64_t sequence = 0;
        std::optional<RespawnBindingSample> startGame;
        std::optional<RespawnBindingSample> ready;
        bool reported = false;
    };
    std::mutex mRespawnBindingMutex;
    std::unordered_map<std::string, RespawnBindingRecord> mRespawnBindings;
    std::uint64_t mRespawnBindingSequence = 0;
    void sampleRespawnBindings(Level& level) noexcept;
    std::atomic_bool mRespawnBindingReady{false};
    void clearRespawnBindings();
    void eraseRespawnBinding(SessionIdentity const& identity);
    bool validateRespawnBindingAbi();
    bool validateInitialLoadingAbi();
    MovementPositionProbe                                 mMovementProbe;
    std::atomic_bool                                      mMovementProbeEnabled{false};
    std::atomic_uint64_t                                  mMovementProbeTick{0};
    std::atomic_bool                                      mOutboundSnapshotVerified{false};
    std::mutex                                            mOutboundSnapshotMutex;
    bool                                                  mOutboundBroadcastHookInstalled = false;
    std::atomic_bool                                      mChunkRequestAdapterReady{false};
    std::atomic_bool                                      mInboundBoundaryObserved{false};
    bool                                                  mInboundReceiveHookInstalled = false;
    std::array<std::atomic_uint64_t, 6>                  mStageProbeCounters{};
    std::atomic_bool                                      mStageProbeReady{false};
    bool                                                  mStageProbeInboundHookInstalled = false;
    bool                                                  mStageProbeSendHookInstalled = false;
    std::array<
        std::atomic_uint64_t,
        static_cast<std::size_t>(StageDiagnosticStage::Count)
    >                                                     mStageDiagnosticCounters{};
    std::atomic_bool                                      mStageDiagnosticReady{false};
    bool                                                  mStageDiagnosticAuthHookInstalled = false;
    bool                                                  mStageDiagnosticValidationHookInstalled = false;
    StageDiagnosticFault                                  mStageDiagnosticFault =
        StageDiagnosticFault::Unset;
#endif
};

} // namespace magicstar
