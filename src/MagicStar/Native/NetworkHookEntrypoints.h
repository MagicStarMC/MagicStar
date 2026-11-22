#pragma once

#include "mc/network/BatchedNetworkPeer.h"
#include "mc/network/IPacketHandlerDispatcher.h"
#include "mc/network/NetworkSystem.h"

#include <chrono>
#include <memory>
#include <string>

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#    include "mc/network/LoopbackPacketSender.h"
#    include "mc/network/NetworkIdentifierWithSubId.h"
#    include "mc/network/ServerNetworkHandler.h"
#    include "mc/network/packet/LoginPacket.h"
#    include <vector>
#endif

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

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
using BroadcastOrigin = decltype(&LoopbackPacketSender::$sendToClients);
using LegacyLoginOrigin = void (ServerNetworkHandler::*)(NetworkIdentifier const&, std::shared_ptr<LoginPacket>);
using SingleSend = void (*)(NetworkSystem&, NetworkIdentifier const&, Packet const&, SubClientId);

void sendSingle(NetworkSystem&, NetworkIdentifier const&, Packet const&, SubClientId, SingleSend);
void sendBroadcast(LoopbackPacketSender&, std::vector<NetworkIdentifierWithSubId> const&, Packet const&,
                   BroadcastOrigin const&, SingleSend);
void handleLegacyLogin(ServerNetworkHandler&, NetworkIdentifier const&, std::shared_ptr<LoginPacket>,
                       LegacyLoginOrigin const&);
#endif

} // namespace magicstar::native
