// Compile-only typed measurements of possible same-owner prerequisites.
#if !defined(LL_PLAT_S) || defined(LL_PLAT_C)
#error This probe requires the dedicated server SDK.
#endif
#include "mc/network/NetworkSystem.h"
#include "mc/network/NetworkConnection.h"
#include "mc/network/NetworkIdentifier.h"
#include "mc/network/ServerNetworkSystem.h"
#include "mc/network/ServerNetherNetConnector.h"
#include "mc/network/RakNetConnector.h"
#include "mc/network/NetherNetConnector.h"
#include "mc/deps/raknet/RakPeer.h"
#include "mc/server/initialization/DedicatedServerInitializerImpl.h"
// A virtual member address may just encode a slot. Measure the concrete SDK thunks.
#define PROBE(label, method) __declspec(dllexport) auto label() { return &method; }
PROBE(systemCreate, NetworkSystem::$ctor)
PROBE(systemDestroy, NetworkSystem::$dtor)
PROBE(dependencyDestroy, NetworkSystem::Dependencies::$dtor)
PROBE(systemEnqueueSend, NetworkSystem::_sendInternal)
PROBE(serverGetLocalId, ServerNetworkSystem::getLocalNetworkId)
PROBE(dedicatedInit, DedicatedServerInitialization::DedicatedServerInitializerImpl::$initializeServer)
PROBE(rakRawCreate, RakNet::RakPeer::$ctor)
PROBE(rakRawStart, RakNet::RakPeer::$Startup)
PROBE(rakRawStop, RakNet::RakPeer::$Shutdown)
PROBE(rakRawReceive, RakNet::RakPeer::$Receive)
PROBE(rakRawReleasePacket, RakNet::RakPeer::$DeallocatePacket)
PROBE(rakRawClose, RakNet::RakPeer::$CloseConnection)
PROBE(rakRawMarkHandshake, RakNet::RakPeer::$SetApplicationHandshakeCompleted)
PROBE(rakNativePeerSend, RakNetConnector::RakNetNetworkPeer::$sendPacket)
PROBE(rakNativePeerRead, RakNetConnector::RakNetNetworkPeer::$_receivePacket)
PROBE(netherBaseCreate, NetherNetConnector::$ctor)
// Newer headers show this method in the client build only.
// If a server SDK exposes it later, re-evaluate instead of reusing the old result.
template<class T>
concept HasNetherPeerBuilder = requires { &T::_getOrCreatePeer; };
static_assert(!HasNetherPeerBuilder<NetherNetConnector>);
PROBE(netherHandleRequest, ServerNetherNetConnector::$OnSessionRequested)
PROBE(netherHandleOpen, ServerNetherNetConnector::$OnSessionOpen)
#undef PROBE
