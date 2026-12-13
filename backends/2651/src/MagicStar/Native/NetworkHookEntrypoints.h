#pragma once

#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/IPacketHandlerDispatcher.h"
#include "mc/network/NetworkSystem.h"

#include <chrono>
#include <memory>
#include <string>

#    include "mc/network/LoopbackPacketSender.h"
#    include "mc/network/NetworkIdentifierWithSubId.h"
#    include <vector>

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

using BroadcastOrigin = decltype(&LoopbackPacketSender::$sendToClients);
using SingleSend = void (*)(NetworkSystem&, NetworkIdentifier const&, Packet const&, SubClientId);

using MultipleSendOrigin = decltype(&NetworkSystem::sendToMultiple);

void sendP2193BusinessSingle(NetworkSystem&, NetworkIdentifier const&, Packet const&, SubClientId, SingleSend);
void sendP2193BusinessToMultiple(NetworkSystem&, std::vector<NetworkIdentifierWithSubId> const&,
                                 Packet const&, MultipleSendOrigin const&, SingleSend);
void broadcastP2193Business(LoopbackPacketSender&, std::vector<NetworkIdentifierWithSubId> const&,
                            Packet const&, BroadcastOrigin const&, SingleSend);

} // namespace magicstar::native
