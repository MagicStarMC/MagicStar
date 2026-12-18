#pragma once

#if MAGICSTAR_LATEST_P1001_LOGIN_CANARY_BUILD
#include "mc/common/SubClientId.h"

class NetworkIdentifier;
class Packet;
enum class MinecraftPacketIds : int;

namespace magicstar {

class MagicStar;
struct LatestConnectionSelection;

namespace native {

struct BroadcastTerrainReuse;
struct PacketSend;

[[nodiscard]] bool SendP2193Current(
    MagicStar&, NetworkIdentifier const&, Packet const&, SubClientId,
    LatestConnectionSelection const&, PacketSend const&);

void SendP1001Packet(
    MagicStar&, NetworkIdentifier const&, Packet const&, SubClientId,
    LatestConnectionSelection const&, MinecraftPacketIds, PacketSend const&);
void SendP2168Packet(
    MagicStar&, NetworkIdentifier const&, Packet const&, SubClientId,
    LatestConnectionSelection const&, MinecraftPacketIds, PacketSend const&, BroadcastTerrainReuse);
void SendP2193Control(
    MagicStar&, NetworkIdentifier const&, Packet const&, SubClientId,
    LatestConnectionSelection const&, PacketSend const&);
void SendP2193Packet(
    MagicStar&, NetworkIdentifier const&, Packet const&, SubClientId,
    LatestConnectionSelection const&, MinecraftPacketIds, PacketSend const&, BroadcastTerrainReuse);

void DispatchLatestSend(
    MagicStar& plugin,
    NetworkIdentifier const& source,
    Packet const& packet,
    SubClientId recipientSubId,
    LatestConnectionSelection const& captured,
    PacketSend const& origin,
    BroadcastTerrainReuse terrain
);

} // namespace native
} // namespace magicstar
#endif
