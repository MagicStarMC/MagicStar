#pragma once

#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/IPacketHandlerDispatcher.h"
#include "mc/network/NetworkSystem.h"

#include <chrono>
#include <memory>
#include <string>

namespace magicstar::native {

// Borrow the resident original with the SDK's exact receiver type.
using IngressReceiveOrigin = decltype(&BatchedNetworkPeer::$_receivePacket);
using RequestSettingsOrigin = void (*)(IPacketHandlerDispatcher const*, NetworkIdentifier const&,
                                       NetEventCallback&, std::shared_ptr<Packet>&);
using ConnectionCloseOrigin = decltype(&NetworkSystem::$onConnectionClosed);

NetworkPeer::DataStatus receiveIngress(BatchedNetworkPeer&, std::string&,
                                       std::shared_ptr<std::chrono::steady_clock::time_point> const&,
                                       IngressReceiveOrigin const&);
void handleRequestSettings(IPacketHandlerDispatcher const*, NetworkIdentifier const&, NetEventCallback&,
                           std::shared_ptr<Packet>&, RequestSettingsOrigin const&);
void closeConnection(NetworkSystem&, NetworkIdentifier const&, Connection::DisconnectFailReason,
                     std::string const& messageFromServer, std::string const& messageBodyOverride,
                     bool skipDisconnectMessage, Json::Value const&, ConnectionCloseOrigin const&);

} // namespace magicstar::native
