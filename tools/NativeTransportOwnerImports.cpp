// Independent server ABI measurement; compiler and linker only, no test PE is loaded.
#if !defined(LL_PLAT_S) || defined(LL_PLAT_C)
#error This probe requires the dedicated server SDK.
#endif

#include "mc/deps/nether_net/IIdentityAssertionGenerator.h"
#include "mc/deps/raknet/RakPeer.h"
#include "mc/deps/raknet/RakPeerInterface.h"
#include "mc/network/ConnectionDefinition.h"
#include "mc/network/GameConnectionInfo.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/NetworkPeer.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/RakNetConnector.h"
#include "mc/network/RakPeerHelper.h"
#include "mc/network/RemoteConnector.h"
#include "mc/server/initialization/DedicatedServerInitResult.h"
#include "mc/server/initialization/DedicatedServerInitialization.h"

#include <type_traits>
#include <utility>

static_assert(!std::is_aggregate_v<RakPeerHelper>);

#define PROBE(label, member) __declspec(dllexport) auto label() { return &member; }
PROBE(ownerControl, NetworkSystem::$ctor)
PROBE(peerDtor, NetworkPeer::$dtor)
PROBE(peerUpdate, NetworkPeer::$update)
PROBE(peerEncrypted, NetworkPeer::$isEncrypted)
PROBE(peerVtable, NetworkPeer::$vftable)
PROBE(listenerVtable, NetworkEnableDisableListener::$vftable)
PROBE(connectorVtable, Connector::$vftable)
PROBE(remoteCtorThunk, RemoteConnector::$ctor)
PROBE(remoteDtorThunk, RemoteConnector::$dtor)
PROBE(helperStarting, RakPeerHelper::peerStartup)
PROBE(helperInternal, RakPeerHelper::_startupInternal)
PROBE(rakApplicationHandshake, RakNetConnector::$setApplicationHandshakeCompleted)
PROBE(rakIpPort, RakNetConnector::$getIPv4Port)
PROBE(dedicatedInit, DedicatedServerInitialization::initDedicatedServer)
#undef PROBE

// An abstract subclass's constructor might not produce an object reference.
// This inert concrete wrapper forces both ordinary base ctor and dtor.
class InertWrapper final : public RemoteConnector {
public:
    InertWrapper(ConnectionCallbacks& callbacks, brstd::copyable_function<bool() const> allowed)
        : RemoteConnector(callbacks, std::move(allowed)) {}

    bool host(ConnectionDefinition const&, PrivateKeyManager const&) override { return false; }
    bool connect(
        Social::GameConnectionInfo const&, Social::GameConnectionInfo const&,
        std::shared_ptr<NetherNet::IIdentityAssertionGenerator>
    ) override { return false; }
    void disconnect() override {}
    void tick() override {}
    void runEvents() override {}
    bool isServer() const override { return false; }
    void closeNetworkConnection(NetworkIdentifier const&) override {}

    NetworkIdentifier getNetworkIdentifier() const override {
        NetworkIdentifier id{};
        id.mType = NetworkIdentifier::Type::Invalid;
        return id;
    }

    bool setApplicationHandshakeCompleted(NetworkIdentifier const&) override { return false; }
    void setDisableLanSignaling(bool) override {}
    void _onDisable() override {}
    void _onEnable() override {}
};

__declspec(dllexport) RemoteConnector* forceWrapperBoundary(
    Connector::ConnectionCallbacks& callbacks, brstd::copyable_function<bool() const> allowed
) {
    return new InertWrapper(callbacks, std::move(allowed));
}

__declspec(dllexport) RakPeerHelper* forceOrdinaryHelperConstructor() { return new RakPeerHelper(); }
__declspec(dllexport) RakNet::RakPeerInterface* forceOrdinaryPeerConstructor() { return new RakNet::RakPeer(); }
__declspec(dllexport) void forceVirtualPeerDestruction(RakNet::RakPeerInterface* peer) { delete peer; }
