// Compile and prelink only. No BDS process is loaded and no connector is started.
#if !defined(LL_PLAT_S) || defined(LL_PLAT_C)
#error This probe requires the dedicated server SDK.
#endif
#include "mc/network/ServerNetworkSystem.h"
#include "mc/network/ServerNetherNetConnector.h"
#include "mc/network/RemoteConnectorComposite.h"
#include "mc/network/NetworkSessionOwner.h"
#include "mc/network/NetherNetTransportFactory.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/ConnectionDefinition.h"
#include "mc/network/NetworkPeer.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkSystem.h"
#include "mc/network/ClientIdentityAssertionVerifier.h"
#include "mc/deps/nether_net/NetworkID.h"
#include <utility>

// Taking an ordinary virtual method's address may only reference its vtable
// slot. Use the SDK thunks to test separately callable runtime imports.
#define PROBE(label, method) __declspec(dllexport) auto label() { return &method; }
PROBE(events, NetworkSystem::runEvents)
PROBE(incoming, NetworkSystem::$onNewIncomingConnection)
PROBE(closed, NetworkSystem::$onConnectionClosed)
PROBE(hostServer, ServerNetworkSystem::host)
PROBE(session, NetworkSessionOwner::createNetworkSession)
PROBE(netherCtor, ServerNetherNetConnector::$ctor)
PROBE(netherHost, ServerNetherNetConnector::$host)
PROBE(netherClose, ServerNetherNetConnector::$disconnect)
PROBE(netherTick, NetherNetConnector::$tick)
PROBE(netherEvents, NetherNetConnector::$runEvents)
PROBE(rakHost, RakNetConnector::$host)
PROBE(rakClose, RakNetConnector::$disconnect)
PROBE(rakTick, RakNetConnector::$tick)
PROBE(rakEvents, RakNetConnector::$runEvents)
PROBE(factory, NetherNetTransportFactory::$createTransport)
PROBE(networkCtor, NetworkSystem::$ctor)
PROBE(serverCtor, ServerNetworkSystem::$ctor)
#undef PROBE

template<class T>
concept CanMakeRakNet = requires(typename T::ConnectionCallbacks& callbacks, RakPeerHelper::IPSupportInterface& ip,
                                 brstd::copyable_function<bool() const> allowed,
                                 RakNet::RakPeerConfiguration const& config) {
    new T(callbacks, ip, std::move(allowed), config);
};
template<class T>
concept CanInitializePair = requires { &T::initializeNetherNetConnector; &T::initializeRakNetConnector; };

// Stop for re-evaluation if the server gains either entry point.
static_assert(!CanMakeRakNet<RakNetConnector>);
static_assert(!CanInitializePair<RemoteConnectorComposite>);

// Test the public constructor independently of the generated $ctor thunk.
__declspec(dllexport) ServerNetherNetConnector* makeServerConnector(
    NetherNetTransportFactory const& factory, Connector::ConnectionCallbacks& callbacks,
    std::shared_ptr<void> http, brstd::copyable_function<bool() const> allowed,
    gsl::not_null<std::shared_ptr<ClientIdentityAssertionVerifier>> verifier,
    std::optional<NetherNet::NetworkID> id
) {
    return new ServerNetherNetConnector(factory, callbacks, std::move(http), std::move(allowed),
                                        std::move(verifier), std::move(id));
}
